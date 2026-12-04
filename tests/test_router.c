#include "router.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void test_health_and_metrics(void) {
    char root_real[PATH_MAX];
    assert(realpath("./www", root_real) != NULL);

    server_metrics_t metrics = {0};
    atomic_store(&metrics.active_connections, 3);
    atomic_store(&metrics.total_requests, 42);
    atomic_store(&metrics.total_bytes_sent, 1024);

    http_request_t req;
    http_request_init(&req);
    req.method = HTTP_GET;
    strcpy(req.path, "/health");

    buffer_t out;
    assert(buf_init(&out, 512, 4096));
    route_result_t res;
    router_handle(&req, root_real, &metrics, &out, &res);
    assert(res.file_fd == -1);
    assert(strstr((const char *)buf_read_ptr(&out), "200 OK") != NULL);
    assert(strstr((const char *)buf_read_ptr(&out), "{\"status\":\"ok\"}") != NULL);

    buf_reset(&out);
    strcpy(req.path, "/metrics");
    router_handle(&req, root_real, &metrics, &out, &res);
    assert(strstr((const char *)buf_read_ptr(&out), "\"total_requests\":42") != NULL);

    buf_free(&out);
    http_request_reset(&req);
}

static void test_path_traversal_blocked(void) {
    char root_real[PATH_MAX];
    assert(realpath("./www", root_real) != NULL);

    http_request_t req;
    http_request_init(&req);
    req.method = HTTP_GET;
    strcpy(req.path, "/../../etc/passwd");

    buffer_t out;
    assert(buf_init(&out, 512, 4096));
    route_result_t res;
    router_handle(&req, root_real, NULL, &out, &res);
    assert(res.file_fd == -1);
    assert(strstr((const char *)buf_read_ptr(&out), "403 Forbidden") != NULL);

    buf_free(&out);
    http_request_reset(&req);
}

static void test_static_file_and_head(void) {
    char root_real[PATH_MAX];
    assert(realpath("./www", root_real) != NULL);

    http_request_t req;
    http_request_init(&req);
    req.method = HTTP_GET;
    strcpy(req.path, "/");

    buffer_t out;
    assert(buf_init(&out, 512, 4096));
    route_result_t res;
    router_handle(&req, root_real, NULL, &out, &res);
    assert(res.file_fd >= 0);
    assert(res.file_size > 0);
    assert(strstr((const char *)buf_read_ptr(&out), "text/html") != NULL);
    close(res.file_fd);

    buf_reset(&out);
    req.method = HTTP_HEAD;
    router_handle(&req, root_real, NULL, &out, &res);
    assert(res.file_fd == -1);
    assert(strstr((const char *)buf_read_ptr(&out), "200 OK") != NULL);

    buf_free(&out);
    http_request_reset(&req);
}

int main(void) {
    test_health_and_metrics();
    test_path_traversal_blocked();
    test_static_file_and_head();
    printf("[PASS] test_router\n");
    return 0;
}
