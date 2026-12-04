#include "event_loop.h"

#include <unistd.h>

bool event_loop_init(event_loop_t *loop) {
    if (!loop) {
        return false;
    }
    loop->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    return loop->epoll_fd >= 0;
}

void event_loop_destroy(event_loop_t *loop) {
    if (loop && loop->epoll_fd >= 0) {
        close(loop->epoll_fd);
        loop->epoll_fd = -1;
    }
}

bool event_loop_add(event_loop_t *loop, int fd, uint32_t events) {
    struct epoll_event ev = {
        .events = events,
        .data.fd = fd
    };
    return epoll_ctl(loop->epoll_fd, EPOLL_CTL_ADD, fd, &ev) == 0;
}

bool event_loop_mod(event_loop_t *loop, int fd, uint32_t events) {
    struct epoll_event ev = {
        .events = events,
        .data.fd = fd
    };
    return epoll_ctl(loop->epoll_fd, EPOLL_CTL_MOD, fd, &ev) == 0;
}

void event_loop_del(event_loop_t *loop, int fd) {
    epoll_ctl(loop->epoll_fd, EPOLL_CTL_DEL, fd, NULL);
}

int event_loop_wait(event_loop_t *loop, struct epoll_event *events, int max_events, int timeout_ms) {
    return epoll_wait(loop->epoll_fd, events, max_events, timeout_ms);
}
