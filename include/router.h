#ifndef ROUTER_H
#define ROUTER_H

#include "buffer.h"
#include "http_parser.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

typedef struct {
    atomic_uint_fast64_t active_connections;
    atomic_uint_fast64_t total_requests;
    atomic_uint_fast64_t total_bytes_sent;
} server_metrics_t;

typedef struct {
    int file_fd;        /* >= 0 if static file body should be streamed via sendfile(2) */
    off_t file_size;
} route_result_t;

/**
 * Route an HTTP request, writing response headers (and any in-memory body) into `out`.
 * If a static file is matched for GET, `res->file_fd` is opened and `res->file_size` is set.
 * For HEAD requests, `res->file_fd` remains -1 and only headers are written.
 */
void router_handle(const http_request_t *req, const char *doc_root_real,
                   const server_metrics_t *metrics, buffer_t *out, route_result_t *res);

#endif /* ROUTER_H */
