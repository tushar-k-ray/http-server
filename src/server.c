#include "server.h"
#include "http_response.h"
#include "logger.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define CLIENT_EPOLL_BASE (EPOLLET | EPOLLONESHOT | EPOLLRDHUP)

static int64_t monotonic_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec;
}

static int create_listen_socket(int port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        LOG_ERROR("socket() failed: %s", strerror(errno));
        return -1;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        LOG_ERROR("bind(port=%d) failed: %s", port, strerror(errno));
        close(fd);
        return -1;
    }

    if (listen(fd, SOMAXCONN) < 0) {
        LOG_ERROR("listen() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    return fd;
}

static void close_connection(server_t *srv, conn_t *conn) {
    int fd = conn->fd;

    pthread_mutex_lock(&srv->conns_mutex);
    if (fd >= 0 && (size_t)fd < srv->max_fds && srv->conns[fd] == conn) {
        srv->conns[fd] = NULL;
    }
    pthread_mutex_unlock(&srv->conns_mutex);

    event_loop_del(&srv->loop, fd);
    close(fd);
    conn_destroy(conn);
    atomic_fetch_sub(&srv->metrics.active_connections, 1);
}

static void rearm_connection(server_t *srv, conn_t *conn, uint32_t events) {
    int fd = conn->fd;
    atomic_store(&conn->in_flight, false);
    if (!event_loop_mod(&srv->loop, fd, events | CLIENT_EPOLL_BASE)) {
        /* Reactor/fd closed concurrently or error */
        if (errno != EBADF && errno != ENOENT) {
            LOG_WARN("epoll_mod(fd=%d) failed: %s", fd, strerror(errno));
        }
    }
}

static bool flush_write(conn_t *conn) {
    server_t *srv = conn->srv;

    /* 1. Flush in-memory headers/body */
    while (buf_readable(&conn->write_buf) > 0) {
        ssize_t n = write(conn->fd, buf_read_ptr(&conn->write_buf), buf_readable(&conn->write_buf));
        if (n > 0) {
            buf_consume(&conn->write_buf, (size_t)n);
            atomic_fetch_add(&srv->metrics.total_bytes_sent, (uint64_t)n);
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return false; /* Wait for EPOLLOUT */
        } else {
            conn->state = CONN_CLOSING;
            return false;
        }
    }

    /* 2. Zero-copy static file body via sendfile(2) */
    while (conn->file_fd >= 0 && conn->file_remaining > 0) {
        ssize_t n = sendfile(conn->fd, conn->file_fd, &conn->file_offset, conn->file_remaining);
        if (n > 0) {
            conn->file_remaining -= (size_t)n;
            atomic_fetch_add(&srv->metrics.total_bytes_sent, (uint64_t)n);
        } else if (n == 0) {
            /* Unexpected EOF on file */
            break;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return false; /* Wait for EPOLLOUT */
        } else {
            conn->state = CONN_CLOSING;
            return false;
        }
    }

    return true; /* Entire response sent */
}

static void worker_handle_conn(void *arg) {
    conn_t *conn = (conn_t *)arg;
    server_t *srv = conn->srv;
    atomic_store(&conn->last_active_sec, monotonic_sec());

    for (;;) {
        if (conn->state == CONN_READING) {
            bool peer_eof = false;
            for (;;) {
                if (!buf_ensure_writable(&conn->read_buf, 4096)) {
                    http_response_build_error(&conn->write_buf, 413, "Payload Too Large", false);
                    conn->keep_alive = false;
                    conn->state = CONN_WRITING;
                    goto do_write;
                }
                ssize_t n = read(conn->fd, buf_write_ptr(&conn->read_buf), buf_writable(&conn->read_buf));
                if (n > 0) {
                    conn->read_buf.write_idx += (size_t)n;
                } else if (n == 0) {
                    peer_eof = true;
                    break;
                } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                } else {
                    close_connection(srv, conn);
                    return;
                }
            }

            parse_state_t ps = http_parser_feed(&conn->req, &conn->read_buf);
            if (ps == PARSE_ERROR) {
                http_response_build_error(&conn->write_buf, conn->req.error_status, NULL, false);
                conn->keep_alive = false;
                conn->state = CONN_WRITING;
            } else if (ps == PARSE_COMPLETE) {
                atomic_fetch_add(&srv->metrics.total_requests, 1);
                route_result_t rres;
                router_handle(&conn->req, srv->doc_root_real, &srv->metrics, &conn->write_buf, &rres);
                conn->file_fd = rres.file_fd;
                conn->file_offset = 0;
                conn->file_remaining = (size_t)rres.file_size;
                conn->keep_alive = conn->req.keep_alive;
                conn->state = CONN_WRITING;
            } else {
                /* Partial request */
                if (peer_eof || (conn->pending_events & EPOLLRDHUP)) {
                    close_connection(srv, conn);
                    return;
                }
                rearm_connection(srv, conn, EPOLLIN);
                return;
            }
        }

do_write:
        if (conn->state == CONN_WRITING) {
            if (!flush_write(conn)) {
                if (conn->state == CONN_CLOSING) {
                    close_connection(srv, conn);
                    return;
                }
                rearm_connection(srv, conn, EPOLLOUT);
                return;
            }

            if (!conn->keep_alive) {
                close_connection(srv, conn);
                return;
            }

            conn_reset_for_next_request(conn);
            if (buf_readable(&conn->read_buf) > 0) {
                /* Pipelined request already in read_buf: process immediately */
                parse_state_t ps = http_parser_feed(&conn->req, &conn->read_buf);
                if (ps == PARSE_ERROR) {
                    http_response_build_error(&conn->write_buf, conn->req.error_status, NULL, false);
                    conn->keep_alive = false;
                    conn->state = CONN_WRITING;
                    goto do_write;
                } else if (ps == PARSE_COMPLETE) {
                    atomic_fetch_add(&srv->metrics.total_requests, 1);
                    route_result_t rres;
                    router_handle(&conn->req, srv->doc_root_real, &srv->metrics, &conn->write_buf, &rres);
                    conn->file_fd = rres.file_fd;
                    conn->file_offset = 0;
                    conn->file_remaining = (size_t)rres.file_size;
                    conn->keep_alive = conn->req.keep_alive;
                    conn->state = CONN_WRITING;
                    goto do_write;
                }
            }

            if (conn->pending_events & EPOLLRDHUP) {
                close_connection(srv, conn);
                return;
            }
            rearm_connection(srv, conn, EPOLLIN);
            return;
        }
    }
}

static void accept_clients(server_t *srv) {
    int64_t now = monotonic_sec();
    for (;;) {
        struct sockaddr_in client_addr;
        socklen_t len = sizeof(client_addr);
        int client_fd = accept4(srv->listen_fd, (struct sockaddr *)&client_addr, &len,
                                SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client_fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            LOG_WARN("accept4() failed: %s", strerror(errno));
            break;
        }

        if ((size_t)client_fd >= srv->max_fds) {
            LOG_WARN("Max FDs (%zu) reached, rejecting fd=%d", srv->max_fds, client_fd);
            close(client_fd);
            continue;
        }

        int nodelay = 1;
        setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

        conn_t *conn = conn_create(client_fd, srv, now);
        if (!conn) {
            close(client_fd);
            continue;
        }

        pthread_mutex_lock(&srv->conns_mutex);
        srv->conns[client_fd] = conn;
        pthread_mutex_unlock(&srv->conns_mutex);

        atomic_fetch_add(&srv->metrics.active_connections, 1);

        if (!event_loop_add(&srv->loop, client_fd, EPOLLIN | CLIENT_EPOLL_BASE)) {
            close_connection(srv, conn);
        }
    }
}

static void sweep_idle_connections(server_t *srv, int64_t now) {
    if (srv->cfg.idle_timeout_sec <= 0) {
        return;
    }

    pthread_mutex_lock(&srv->conns_mutex);
    for (size_t i = 0; i < srv->max_fds; i++) {
        conn_t *conn = srv->conns[i];
        if (!conn) {
            continue;
        }
        if (atomic_load(&conn->in_flight)) {
            continue;
        }
        int64_t last = atomic_load(&conn->last_active_sec);
        if (now - last >= srv->cfg.idle_timeout_sec) {
            int fd = conn->fd;
            srv->conns[i] = NULL;
            event_loop_del(&srv->loop, fd);
            close(fd);
            conn_destroy(conn);
            atomic_fetch_sub(&srv->metrics.active_connections, 1);
            LOG_DEBUG("Closed idle connection fd=%d", fd);
        }
    }
    pthread_mutex_unlock(&srv->conns_mutex);
}

bool server_init(server_t *srv, const server_config_t *cfg) {
    memset(srv, 0, sizeof(*srv));
    srv->cfg = *cfg;
    srv->listen_fd = -1;
    srv->stop_event_fd = -1;
    srv->loop.epoll_fd = -1;
    srv->max_fds = SERVER_MAX_FDS;

    if (!realpath(cfg->doc_root, srv->doc_root_real)) {
        LOG_ERROR("Invalid doc_root '%s': %s", cfg->doc_root, strerror(errno));
        return false;
    }

    srv->conns = calloc(srv->max_fds, sizeof(conn_t *));
    if (!srv->conns) {
        return false;
    }
    pthread_mutex_init(&srv->conns_mutex, NULL);

    srv->listen_fd = create_listen_socket(cfg->port);
    if (srv->listen_fd < 0) {
        server_destroy(srv);
        return false;
    }

    srv->stop_event_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (srv->stop_event_fd < 0) {
        server_destroy(srv);
        return false;
    }

    if (!event_loop_init(&srv->loop)) {
        server_destroy(srv);
        return false;
    }

    if (!event_loop_add(&srv->loop, srv->listen_fd, EPOLLIN | EPOLLET) ||
        !event_loop_add(&srv->loop, srv->stop_event_fd, EPOLLIN)) {
        server_destroy(srv);
        return false;
    }

    srv->pool = thread_pool_create(cfg->num_workers, 4096);
    if (!srv->pool) {
        server_destroy(srv);
        return false;
    }

    atomic_init(&srv->running, true);
    LOG_INFO("Server initialized on port %d (workers=%zu, doc_root=%s, timeout=%ds)",
             cfg->port, cfg->num_workers, srv->doc_root_real, cfg->idle_timeout_sec);
    return true;
}

void server_run(server_t *srv) {
    struct epoll_event events[SERVER_EPOLL_BATCH];
    int64_t last_sweep = monotonic_sec();

    while (atomic_load(&srv->running)) {
        int n = event_loop_wait(&srv->loop, events, SERVER_EPOLL_BATCH, 1000);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOG_ERROR("epoll_wait() failed: %s", strerror(errno));
            break;
        }

        for (int i = 0; i < n; i++) {
            int fd = events[i].data.fd;
            uint32_t ev = events[i].events;

            if (fd == srv->stop_event_fd) {
                eventfd_t count;
                if (eventfd_read(fd, &count) < 0 && errno != EAGAIN && errno != EINTR) {
                    LOG_WARN("eventfd_read() during shutdown failed: %s", strerror(errno));
                }
                atomic_store(&srv->running, false);
                break;
            }

            if (fd == srv->listen_fd) {
                accept_clients(srv);
                continue;
            }

            pthread_mutex_lock(&srv->conns_mutex);
            conn_t *conn = ((size_t)fd < srv->max_fds) ? srv->conns[fd] : NULL;
            if (conn) {
                atomic_store(&conn->in_flight, true);
            }
            pthread_mutex_unlock(&srv->conns_mutex);

            if (!conn) {
                continue;
            }

            if ((ev & EPOLLERR) || ((ev & EPOLLHUP) && !(ev & EPOLLIN))) {
                close_connection(srv, conn);
                continue;
            }

            conn->pending_events = ev;
            if (!thread_pool_submit(srv->pool, worker_handle_conn, conn)) {
                close_connection(srv, conn);
            }
        }

        int64_t now = monotonic_sec();
        if (now - last_sweep >= 1) {
            sweep_idle_connections(srv, now);
            last_sweep = now;
        }
    }
}

void server_stop(server_t *srv) {
    if (!srv) {
        return;
    }
    atomic_store(&srv->running, false);
    if (srv->stop_event_fd >= 0) {
        uint64_t one = 1;
        ssize_t r = write(srv->stop_event_fd, &one, sizeof(one));
        (void)r;
    }
}

void server_destroy(server_t *srv) {
    if (!srv) {
        return;
    }

    if (srv->pool) {
        thread_pool_destroy(srv->pool);
        srv->pool = NULL;
    }

    if (srv->conns) {
        pthread_mutex_lock(&srv->conns_mutex);
        for (size_t i = 0; i < srv->max_fds; i++) {
            if (srv->conns[i]) {
                close(srv->conns[i]->fd);
                conn_destroy(srv->conns[i]);
                srv->conns[i] = NULL;
            }
        }
        pthread_mutex_unlock(&srv->conns_mutex);
        free(srv->conns);
        srv->conns = NULL;
    }

    event_loop_destroy(&srv->loop);

    if (srv->listen_fd >= 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
    }
    if (srv->stop_event_fd >= 0) {
        close(srv->stop_event_fd);
        srv->stop_event_fd = -1;
    }

    pthread_mutex_destroy(&srv->conns_mutex);
}
