#ifndef SERVER_H
#define SERVER_H

#include "connection.h"
#include "event_loop.h"
#include "router.h"
#include "thread_pool.h"
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

#define SERVER_MAX_FDS     8192
#define SERVER_EPOLL_BATCH 128

typedef struct {
    int port;
    size_t num_workers;
    const char *doc_root;
    int idle_timeout_sec;
} server_config_t;

typedef struct server {
    server_config_t cfg;
    char doc_root_real[PATH_MAX];

    int listen_fd;
    int stop_event_fd;

    event_loop_t loop;
    thread_pool_t *pool;

    conn_t **conns;
    size_t max_fds;
    pthread_mutex_t conns_mutex;

    server_metrics_t metrics;
    atomic_bool running;
} server_t;

/** Initialize the server (socket, epoll, thread pool, doc_root). */
bool server_init(server_t *srv, const server_config_t *cfg);

/** Run the reactor event loop until server_stop() is called. */
void server_run(server_t *srv);

/** Signal the reactor to stop cleanly (async-signal-safe via eventfd). */
void server_stop(server_t *srv);

/** Clean up all server resources, join workers, and close remaining connections. */
void server_destroy(server_t *srv);

#endif /* SERVER_H */
