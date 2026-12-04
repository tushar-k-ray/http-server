#include "http_response.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

const char *http_status_reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 414: return "URI Too Long";
        case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 505: return "HTTP Version Not Supported";
        default:  return "Unknown";
    }
}

const char *http_mime_type(const char *path) {
    if (!path) {
        return "application/octet-stream";
    }
    const char *dot = strrchr(path, '.');
    if (!dot) {
        return "application/octet-stream";
    }
    if (strcasecmp(dot, ".html") == 0 || strcasecmp(dot, ".htm") == 0) return "text/html; charset=utf-8";
    if (strcasecmp(dot, ".css") == 0)  return "text/css; charset=utf-8";
    if (strcasecmp(dot, ".js") == 0)   return "application/javascript; charset=utf-8";
    if (strcasecmp(dot, ".json") == 0) return "application/json; charset=utf-8";
    if (strcasecmp(dot, ".txt") == 0)  return "text/plain; charset=utf-8";
    if (strcasecmp(dot, ".svg") == 0)  return "image/svg+xml";
    if (strcasecmp(dot, ".png") == 0)  return "image/png";
    if (strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0) return "image/jpeg";
    if (strcasecmp(dot, ".ico") == 0)  return "image/x-icon";
    return "application/octet-stream";
}

bool http_response_write_headers(buffer_t *out, int status, const char *content_type,
                                 size_t content_length, bool keep_alive) {
    char date_buf[64];
    time_t now = time(NULL);
    struct tm gmt;
    gmtime_r(&now, &gmt);
    strftime(date_buf, sizeof(date_buf), "%a, %d %b %Y %H:%M:%S GMT", &gmt);

    return buf_appendf(
        out,
        "HTTP/1.1 %d %s\r\n"
        "Date: %s\r\n"
        "Server: c11-epoll-http/1.0\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: %s\r\n"
        "\r\n",
        status, http_status_reason(status),
        date_buf,
        content_type ? content_type : "application/octet-stream",
        content_length,
        keep_alive ? "keep-alive" : "close"
    );
}

bool http_response_build(buffer_t *out, int status, const char *content_type,
                         const void *body, size_t body_len, bool keep_alive, bool headers_only) {
    if (!http_response_write_headers(out, status, content_type, body_len, keep_alive)) {
        return false;
    }
    if (!headers_only && body && body_len > 0) {
        return buf_append(out, body, body_len);
    }
    return true;
}

bool http_response_build_error(buffer_t *out, int status, const char *detail, bool keep_alive) {
    char json_buf[256];
    const char *reason = http_status_reason(status);
    int n = snprintf(json_buf, sizeof(json_buf),
                     "{\"error\":%d,\"message\":\"%s\"}\n",
                     status, detail ? detail : reason);
    if (n < 0) {
        return false;
    }
    return http_response_build(out, status, "application/json; charset=utf-8",
                               json_buf, (size_t)n, keep_alive, false);
}
