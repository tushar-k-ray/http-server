#ifndef CONNECTION_H
#define CONNECTION_H

#include "buffer.h"
#include "http_parser.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

#define CONN_READ_INIT_CAP  8192
#define CONN_READ_MAX_CAP   (1024 * 1024 + 32768)
#define CONN_WRITE_INIT_CAP 8192
#define CONN_WRITE_MAX_CAP  (2 * 1024 * 1024)

typedef enum {
    CONN_READING = 0,
    CONN_WRITING,
    CONN_CLOSING
} conn_state_t;

struct server;

typedef struct {
    int fd;
    struct server *srv;
    conn_state_t state;

    buffer_t read_buf;
    buffer_t write_buf;
    http_request_t req;

    int file_fd;
    off_t file_offset;
    size_t file_remaining;

    bool keep_alive;
    uint32_t pending_events;

    atomic_bool in_flight;
    atomic_int_least64_t last_active_sec;
} conn_t;

/** Allocate and initialize a connection for `fd`. Returns NULL on failure. */
conn_t *conn_create(int fd, struct server *srv, int64_t now_sec);

/** Free all resources owned by `conn` (does NOT close `conn->fd`). */
void conn_destroy(conn_t *conn);

/** Reset per-request state on `conn` for HTTP/1.1 keep-alive reuse. */
void conn_reset_for_next_request(conn_t *conn);

#endif /* CONNECTION_H */
