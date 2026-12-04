#include "http_parser.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void http_request_init(http_request_t *req) {
    memset(req, 0, sizeof(*req));
    req->method = HTTP_UNKNOWN;
    req->state = PARSE_REQUEST_LINE;
    req->keep_alive = true;
}

void http_request_reset(http_request_t *req) {
    free(req->body);
    http_request_init(req);
}

const char *http_method_str(http_method_t method) {
    switch (method) {
        case HTTP_GET:     return "GET";
        case HTTP_HEAD:    return "HEAD";
        case HTTP_POST:    return "POST";
        case HTTP_OPTIONS: return "OPTIONS";
        default:           return "UNKNOWN";
    }
}

const char *http_request_get_header(const http_request_t *req, const char *name) {
    if (!req || !name) {
        return NULL;
    }
    for (size_t i = 0; i < req->header_count; i++) {
        if (strcasecmp(req->headers[i].name, name) == 0) {
            return req->headers[i].value;
        }
    }
    return NULL;
}

static parse_state_t fail_req(http_request_t *req, int status) {
    req->state = PARSE_ERROR;
    req->error_status = status;
    return PARSE_ERROR;
}

static bool parse_request_line(http_request_t *req, const char *line, size_t len) {
    /* Format: METHOD SP request-target SP HTTP/1.x */
    const char *sp1 = memchr(line, ' ', len);
    if (!sp1 || sp1 == line) {
        fail_req(req, 400);
        return false;
    }

    size_t method_len = (size_t)(sp1 - line);
    if (method_len == 3 && memcmp(line, "GET", 3) == 0) {
        req->method = HTTP_GET;
    } else if (method_len == 4 && memcmp(line, "HEAD", 4) == 0) {
        req->method = HTTP_HEAD;
    } else if (method_len == 4 && memcmp(line, "POST", 4) == 0) {
        req->method = HTTP_POST;
    } else if (method_len == 7 && memcmp(line, "OPTIONS", 7) == 0) {
        req->method = HTTP_OPTIONS;
    } else {
        /* Validate token characters for unknown method */
        for (size_t i = 0; i < method_len; i++) {
            if (!isupper((unsigned char)line[i])) {
                fail_req(req, 400);
                return false;
            }
        }
        req->method = HTTP_UNKNOWN;
        fail_req(req, 501);
        return false;
    }

    const char *target_start = sp1 + 1;
    size_t rem = len - (size_t)(target_start - line);
    const char *sp2 = memchr(target_start, ' ', rem);
    if (!sp2 || sp2 == target_start) {
        fail_req(req, 400);
        return false;
    }

    size_t target_len = (size_t)(sp2 - target_start);
    const char *qmark = memchr(target_start, '?', target_len);
    size_t path_len = qmark ? (size_t)(qmark - target_start) : target_len;
    if (path_len == 0 || path_len >= HTTP_MAX_PATH_LEN) {
        fail_req(req, path_len == 0 ? 400 : 414);
        return false;
    }
    memcpy(req->path, target_start, path_len);
    req->path[path_len] = '\0';

    if (qmark) {
        size_t qlen = target_len - path_len - 1;
        if (qlen >= HTTP_MAX_QUERY_LEN) {
            fail_req(req, 414);
            return false;
        }
        memcpy(req->query, qmark + 1, qlen);
        req->query[qlen] = '\0';
    }

    const char *ver = sp2 + 1;
    size_t ver_len = len - (size_t)(ver - line);
    if (ver_len != 8 || memcmp(ver, "HTTP/1.", 7) != 0) {
        fail_req(req, 400);
        return false;
    }
    if (ver[7] == '1') {
        req->version_minor = 1;
        req->keep_alive = true;
    } else if (ver[7] == '0') {
        req->version_minor = 0;
        req->keep_alive = false;
    } else {
        fail_req(req, 505);
        return false;
    }

    return true;
}

static bool parse_header_line(http_request_t *req, const char *line, size_t len) {
    const char *colon = memchr(line, ':', len);
    if (!colon || colon == line) {
        fail_req(req, 400);
        return false;
    }

    size_t name_len = (size_t)(colon - line);
    if (name_len >= HTTP_MAX_NAME_LEN) {
        fail_req(req, 431);
        return false;
    }
    /* Reject whitespace in header name per RFC 7230 */
    for (size_t i = 0; i < name_len; i++) {
        if (isspace((unsigned char)line[i])) {
            fail_req(req, 400);
            return false;
        }
    }

    const char *val = colon + 1;
    size_t val_len = len - name_len - 1;
    while (val_len > 0 && (*val == ' ' || *val == '\t')) {
        val++;
        val_len--;
    }
    while (val_len > 0 && (val[val_len - 1] == ' ' || val[val_len - 1] == '\t')) {
        val_len--;
    }
    if (val_len >= HTTP_MAX_VALUE_LEN) {
        fail_req(req, 431);
        return false;
    }

    if (req->header_count >= HTTP_MAX_HEADERS) {
        fail_req(req, 431);
        return false;
    }

    http_header_t *hdr = &req->headers[req->header_count++];
    memcpy(hdr->name, line, name_len);
    hdr->name[name_len] = '\0';
    memcpy(hdr->value, val, val_len);
    hdr->value[val_len] = '\0';

    if (strcasecmp(hdr->name, "Host") == 0) {
        req->has_host = true;
    } else if (strcasecmp(hdr->name, "Connection") == 0) {
        if (strcasecmp(hdr->value, "close") == 0) {
            req->keep_alive = false;
        } else if (strcasecmp(hdr->value, "keep-alive") == 0) {
            req->keep_alive = true;
        }
    } else if (strcasecmp(hdr->name, "Content-Length") == 0) {
        if (hdr->value[0] == '\0' || hdr->value[0] == '-') {
            fail_req(req, 400);
            return false;
        }
        char *end = NULL;
        errno = 0;
        unsigned long long cl = strtoull(hdr->value, &end, 10);
        if (errno != 0 || !end || *end != '\0') {
            fail_req(req, 400);
            return false;
        }
        if (cl > HTTP_MAX_BODY_BYTES) {
            fail_req(req, 413);
            return false;
        }
        req->content_length = (size_t)cl;
    } else if (strcasecmp(hdr->name, "Transfer-Encoding") == 0) {
        /* Chunked transfer-encoding is not implemented in core HTTP/1.1 scope */
        fail_req(req, 501);
        return false;
    }

    return true;
}

parse_state_t http_parser_feed(http_request_t *req, buffer_t *buf) {
    if (!req || !buf) {
        return PARSE_ERROR;
    }

    while (req->state != PARSE_COMPLETE && req->state != PARSE_ERROR) {
        if (req->state == PARSE_REQUEST_LINE || req->state == PARSE_HEADERS) {
            ssize_t crlf = buf_find_crlf(buf);
            if (crlf < 0) {
                if (req->header_bytes_seen + buf_readable(buf) > HTTP_MAX_HEADER_BYTES) {
                    return fail_req(req, 431);
                }
                break; /* Need more data */
            }

            size_t line_len = (size_t)crlf;
            req->header_bytes_seen += line_len + 2;
            if (req->header_bytes_seen > HTTP_MAX_HEADER_BYTES) {
                return fail_req(req, 431);
            }

            const char *line = (const char *)buf_read_ptr(buf);
            if (req->state == PARSE_REQUEST_LINE) {
                /* Skip leading empty CRLF if any? No, strict RFC: error or allow 1. Strict here. */
                if (!parse_request_line(req, line, line_len)) {
                    buf_consume(buf, line_len + 2);
                    return PARSE_ERROR;
                }
                req->state = PARSE_HEADERS;
                buf_consume(buf, line_len + 2);
            } else {
                if (line_len == 0) {
                    buf_consume(buf, 2);
                    if (req->version_minor == 1 && !req->has_host) {
                        return fail_req(req, 400);
                    }
                    if (req->content_length > 0) {
                        req->body = malloc(req->content_length + 1);
                        if (!req->body) {
                            return fail_req(req, 500);
                        }
                        req->state = PARSE_BODY;
                    } else {
                        req->state = PARSE_COMPLETE;
                    }
                } else {
                    if (!parse_header_line(req, line, line_len)) {
                        buf_consume(buf, line_len + 2);
                        return PARSE_ERROR;
                    }
                    buf_consume(buf, line_len + 2);
                }
            }
        } else if (req->state == PARSE_BODY) {
            size_t avail = buf_readable(buf);
            if (avail == 0) {
                break;
            }
            size_t need = req->content_length - req->body_len;
            size_t take = avail < need ? avail : need;
            memcpy(req->body + req->body_len, buf_read_ptr(buf), take);
            req->body_len += take;
            buf_consume(buf, take);

            if (req->body_len == req->content_length) {
                req->body[req->body_len] = '\0';
                req->state = PARSE_COMPLETE;
            }
        }
    }

    return req->state;
}
