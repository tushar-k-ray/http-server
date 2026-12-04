#include "connection.h"

#include <stdlib.h>
#include <unistd.h>

conn_t *conn_create(int fd, struct server *srv, int64_t now_sec) {
    conn_t *conn = calloc(1, sizeof(*conn));
    if (!conn) {
        return NULL;
    }

    conn->fd = fd;
    conn->srv = srv;
    conn->state = CONN_READING;
    conn->file_fd = -1;
    conn->keep_alive = true;
    atomic_init(&conn->in_flight, false);
    atomic_init(&conn->last_active_sec, now_sec);

    if (!buf_init(&conn->read_buf, CONN_READ_INIT_CAP, CONN_READ_MAX_CAP) ||
        !buf_init(&conn->write_buf, CONN_WRITE_INIT_CAP, CONN_WRITE_MAX_CAP)) {
        buf_free(&conn->read_buf);
        buf_free(&conn->write_buf);
        free(conn);
        return NULL;
    }

    http_request_init(&conn->req);
    return conn;
}

void conn_destroy(conn_t *conn) {
    if (!conn) {
        return;
    }
    if (conn->file_fd >= 0) {
        close(conn->file_fd);
        conn->file_fd = -1;
    }
    http_request_reset(&conn->req);
    buf_free(&conn->read_buf);
    buf_free(&conn->write_buf);
    free(conn);
}

void conn_reset_for_next_request(conn_t *conn) {
    if (conn->file_fd >= 0) {
        close(conn->file_fd);
        conn->file_fd = -1;
    }
    conn->file_offset = 0;
    conn->file_remaining = 0;
    buf_reset(&conn->write_buf);
    http_request_reset(&conn->req);
    conn->state = CONN_READING;
}
