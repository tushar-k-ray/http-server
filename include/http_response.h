#ifndef HTTP_RESPONSE_H
#define HTTP_RESPONSE_H

#include "buffer.h"
#include <stdbool.h>
#include <stddef.h>

/** Return standard HTTP/1.1 reason phrase for a status code. */
const char *http_status_reason(int status);

/** Infer MIME type from file extension (defaults to application/octet-stream). */
const char *http_mime_type(const char *path);

/**
 * Append HTTP/1.1 status line and standard headers (Date, Server, Content-Type,
 * Content-Length, Connection) to `out`.
 */
bool http_response_write_headers(buffer_t *out, int status, const char *content_type,
                                 size_t content_length, bool keep_alive);

/** Build a complete HTTP/1.1 response with an in-memory body (body may be NULL if body_len == 0). */
bool http_response_build(buffer_t *out, int status, const char *content_type,
                         const void *body, size_t body_len, bool keep_alive, bool headers_only);

/** Build a plain-text or JSON error response. */
bool http_response_build_error(buffer_t *out, int status, const char *detail, bool keep_alive);

#endif /* HTTP_RESPONSE_H */
