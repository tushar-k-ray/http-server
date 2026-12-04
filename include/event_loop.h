#ifndef EVENT_LOOP_H
#define EVENT_LOOP_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/epoll.h>

typedef struct {
    int epoll_fd;
} event_loop_t;

/** Create an epoll instance. Returns false on failure. */
bool event_loop_init(event_loop_t *loop);

/** Close the epoll instance. */
void event_loop_destroy(event_loop_t *loop);

/** Register `fd` with `events` (EPOLL_CTL_ADD). */
bool event_loop_add(event_loop_t *loop, int fd, uint32_t events);

/** Modify `fd` interest mask (EPOLL_CTL_MOD), used to re-arm EPOLLONESHOT. */
bool event_loop_mod(event_loop_t *loop, int fd, uint32_t events);

/** Remove `fd` from epoll (EPOLL_CTL_DEL). */
void event_loop_del(event_loop_t *loop, int fd);

/** Wait for events up to `timeout_ms`. Returns number of events or -1 on error (EINTR possible). */
int event_loop_wait(event_loop_t *loop, struct epoll_event *events, int max_events, int timeout_ms);

#endif /* EVENT_LOOP_H */
