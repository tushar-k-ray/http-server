#include "buffer.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

bool buf_init(buffer_t *buf, size_t initial_cap, size_t max_cap) {
    if (!buf || initial_cap == 0 || initial_cap > max_cap) {
        return false;
    }
    buf->data = malloc(initial_cap);
    if (!buf->data) {
        return false;
    }
    buf->read_idx = 0;
    buf->write_idx = 0;
    buf->capacity = initial_cap;
    buf->max_capacity = max_cap;
    return true;
}

void buf_free(buffer_t *buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    buf->data = NULL;
    buf->read_idx = 0;
    buf->write_idx = 0;
    buf->capacity = 0;
    buf->max_capacity = 0;
}

void buf_reset(buffer_t *buf) {
    if (!buf) {
        return;
    }
    buf->read_idx = 0;
    buf->write_idx = 0;
}

void buf_compact(buffer_t *buf) {
    if (!buf || buf->read_idx == 0) {
        return;
    }
    size_t readable = buf_readable(buf);
    if (readable > 0) {
        memmove(buf->data, buf->data + buf->read_idx, readable);
    }
    buf->read_idx = 0;
    buf->write_idx = readable;
}

bool buf_ensure_writable(buffer_t *buf, size_t needed) {
    if (!buf) {
        return false;
    }
    if (buf_writable(buf) >= needed) {
        return true;
    }

    size_t readable = buf_readable(buf);
    if (buf->capacity - readable >= needed) {
        buf_compact(buf);
        return true;
    }

    if (needed > buf->max_capacity - readable) {
        return false;
    }

    size_t new_cap = buf->capacity;
    size_t required = readable + needed;
    while (new_cap < required) {
        if (new_cap > buf->max_capacity / 2) {
            new_cap = buf->max_capacity;
            break;
        }
        new_cap *= 2;
    }
    if (new_cap < required) {
        return false;
    }

    buf_compact(buf);
    uint8_t *new_data = realloc(buf->data, new_cap);
    if (!new_data) {
        return false;
    }
    buf->data = new_data;
    buf->capacity = new_cap;
    return true;
}

bool buf_append(buffer_t *buf, const void *src, size_t len) {
    if (len == 0) {
        return true;
    }
    if (!src || !buf_ensure_writable(buf, len)) {
        return false;
    }
    memcpy(buf_write_ptr(buf), src, len);
    buf->write_idx += len;
    return true;
}

bool buf_append_str(buffer_t *buf, const char *str) {
    if (!str) {
        return false;
    }
    return buf_append(buf, str, strlen(str));
}

bool buf_appendf(buffer_t *buf, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    va_list args_copy;
    va_copy(args_copy, args);

    int n = vsnprintf(NULL, 0, fmt, args);
    va_end(args);

    if (n < 0) {
        va_end(args_copy);
        return false;
    }

    size_t needed = (size_t)n + 1;
    if (!buf_ensure_writable(buf, needed)) {
        va_end(args_copy);
        return false;
    }

    vsnprintf((char *)buf_write_ptr(buf), needed, fmt, args_copy);
    va_end(args_copy);
    buf->write_idx += (size_t)n;
    return true;
}

void buf_consume(buffer_t *buf, size_t len) {
    if (!buf) {
        return;
    }
    size_t readable = buf_readable(buf);
    if (len >= readable) {
        buf->read_idx = 0;
        buf->write_idx = 0;
    } else {
        buf->read_idx += len;
    }
}

ssize_t buf_find_crlf(const buffer_t *buf) {
    if (!buf) {
        return -1;
    }
    size_t readable = buf_readable(buf);
    if (readable < 2) {
        return -1;
    }
    const uint8_t *p = buf_read_ptr(buf);
    for (size_t i = 0; i + 1 < readable; i++) {
        if (p[i] == '\r' && p[i + 1] == '\n') {
            return (ssize_t)i;
        }
    }
    return -1;
}
