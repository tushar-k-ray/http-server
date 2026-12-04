#ifndef HTTP_PARSER_H
#define HTTP_PARSER_H

#include "buffer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HTTP_MAX_PATH_LEN   1024
#define HTTP_MAX_QUERY_LEN  512
#define HTTP_MAX_HEADERS    32
#define HTTP_MAX_NAME_LEN   64
#define HTTP_MAX_VALUE_LEN  512
#define HTTP_MAX_HEADER_BYTES 16384
#define HTTP_MAX_BODY_BYTES   (1024 * 1024) /* 1 MiB */

typedef enum {
    HTTP_GET = 0,
    HTTP_HEAD,
    HTTP_POST,
    HTTP_OPTIONS,
    HTTP_UNKNOWN
} http_method_t;

typedef enum {
    PARSE_REQUEST_LINE = 0,
    PARSE_HEADERS,
    PARSE_BODY,
    PARSE_COMPLETE,
    PARSE_ERROR
} parse_state_t;

typedef struct {
    char name[HTTP_MAX_NAME_LEN];
    char value[HTTP_MAX_VALUE_LEN];
} http_header_t;

typedef struct {
    http_method_t method;
    char path[HTTP_MAX_PATH_LEN];
    char query[HTTP_MAX_QUERY_LEN];
    int version_minor; /* 0 for HTTP/1.0, 1 for HTTP/1.1 */

    http_header_t headers[HTTP_MAX_HEADERS];
    size_t header_count;

    bool has_host;
    bool keep_alive;
    size_t content_length;
    size_t header_bytes_seen;

    uint8_t *body;
    size_t body_len;

    parse_state_t state;
    int error_status;
} http_request_t;

/** Initialize a request struct for parsing. */
void http_request_init(http_request_t *req);

/** Reset a request struct for keep-alive reuse (frees body if allocated). */
void http_request_reset(http_request_t *req);

/**
 * Incrementally parse bytes from `buf` into `req`.
 * Consumes parsed bytes from `buf`.
 * Returns the resulting parse_state_t (PARSE_COMPLETE, PARSE_ERROR, or in-progress).
 */
parse_state_t http_parser_feed(http_request_t *req, buffer_t *buf);

/** Case-insensitive header lookup. Returns NULL if not found. */
const char *http_request_get_header(const http_request_t *req, const char *name);

/** Return string representation of method. */
const char *http_method_str(http_method_t method);

#endif /* HTTP_PARSER_H */
