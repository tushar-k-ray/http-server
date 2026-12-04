#ifndef BUFFER_H
#define BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/**
 * Growable byte buffer with read/write cursors and a hard maximum capacity.
 */
typedef struct {
    uint8_t *data;
    size_t read_idx;
    size_t write_idx;
    size_t capacity;
    size_t max_capacity;
} buffer_t;

/** Initialize a buffer with initial_cap and hard cap max_cap. Returns false on OOM. */
bool buf_init(buffer_t *buf, size_t initial_cap, size_t max_cap);

/** Free underlying memory and reset fields. */
void buf_free(buffer_t *buf);

/** Reset read/write cursors to 0 without freeing memory. */
void buf_reset(buffer_t *buf);

/** Number of unread bytes currently in the buffer. */
static inline size_t buf_readable(const buffer_t *buf) {
    return buf->write_idx - buf->read_idx;
}

/** Pointer to the start of unread data. */
static inline const uint8_t *buf_read_ptr(const buffer_t *buf) {
    return buf->data + buf->read_idx;
}

/** Pointer to the start of writable space. */
static inline uint8_t *buf_write_ptr(buffer_t *buf) {
    return buf->data + buf->write_idx;
}

/** Remaining writable bytes without compacting or growing. */
static inline size_t buf_writable(const buffer_t *buf) {
    return buf->capacity - buf->write_idx;
}

/** Move unread bytes to the front of the buffer to reclaim consumed space. */
void buf_compact(buffer_t *buf);

/** Ensure at least `needed` writable bytes exist (compacting or growing up to max_capacity). */
bool buf_ensure_writable(buffer_t *buf, size_t needed);

/** Append `len` bytes from `src`. Returns false if max_capacity would be exceeded or OOM. */
bool buf_append(buffer_t *buf, const void *src, size_t len);

/** Append a NUL-terminated C string (excluding the NUL byte). */
bool buf_append_str(buffer_t *buf, const char *str);

/** Append formatted text (vsnprintf). */
bool buf_appendf(buffer_t *buf, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/** Advance read_idx by `len` bytes (clamped to readable bytes). */
void buf_consume(buffer_t *buf, size_t len);

/**
 * Search unread bytes for "\r\n".
 * Returns offset relative to read_idx, or -1 if not found.
 */
ssize_t buf_find_crlf(const buffer_t *buf);

#endif /* BUFFER_H */
