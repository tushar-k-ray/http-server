#include "http_parser.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_simple_get(void) {
    buffer_t b;
    assert(buf_init(&b, 256, 4096));
    assert(buf_append_str(&b,
        "GET /index.html?foo=bar HTTP/1.1\r\n"
        "Host: localhost:8080\r\n"
        "User-Agent: test\r\n"
        "\r\n"));

    http_request_t req;
    http_request_init(&req);
    assert(http_parser_feed(&req, &b) == PARSE_COMPLETE);
    assert(req.method == HTTP_GET);
    assert(strcmp(req.path, "/index.html") == 0);
    assert(strcmp(req.query, "foo=bar") == 0);
    assert(req.version_minor == 1);
    assert(req.keep_alive == true);
    assert(strcmp(http_request_get_header(&req, "user-agent"), "test") == 0);
    assert(buf_readable(&b) == 0);

    http_request_reset(&req);
    buf_free(&b);
}

static void test_fragmented_post(void) {
    const char *raw =
        "POST /echo HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Length: 5\r\n"
        "Connection: close\r\n"
        "\r\n"
        "hello";

    buffer_t b;
    assert(buf_init(&b, 64, 4096));
    http_request_t req;
    http_request_init(&req);

    size_t len = strlen(raw);
    for (size_t i = 0; i < len - 1; i++) {
        assert(buf_append(&b, &raw[i], 1));
        parse_state_t st = http_parser_feed(&req, &b);
        assert(st != PARSE_ERROR && st != PARSE_COMPLETE);
    }

    assert(buf_append(&b, &raw[len - 1], 1));
    assert(http_parser_feed(&req, &b) == PARSE_COMPLETE);
    assert(req.method == HTTP_POST);
    assert(req.keep_alive == false);
    assert(req.body_len == 5);
    assert(memcmp(req.body, "hello", 5) == 0);

    http_request_reset(&req);
    buf_free(&b);
}

static void test_missing_host_http11(void) {
    buffer_t b;
    assert(buf_init(&b, 256, 4096));
    assert(buf_append_str(&b, "GET / HTTP/1.1\r\n\r\n"));

    http_request_t req;
    http_request_init(&req);
    assert(http_parser_feed(&req, &b) == PARSE_ERROR);
    assert(req.error_status == 400);

    http_request_reset(&req);
    buf_free(&b);
}

static void test_pipelined_requests(void) {
    buffer_t b;
    assert(buf_init(&b, 256, 4096));
    assert(buf_append_str(&b,
        "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "HEAD /metrics HTTP/1.1\r\nHost: localhost\r\n\r\n"));

    http_request_t req;
    http_request_init(&req);
    assert(http_parser_feed(&req, &b) == PARSE_COMPLETE);
    assert(req.method == HTTP_GET);
    assert(strcmp(req.path, "/health") == 0);

    http_request_reset(&req);
    assert(http_parser_feed(&req, &b) == PARSE_COMPLETE);
    assert(req.method == HTTP_HEAD);
    assert(strcmp(req.path, "/metrics") == 0);
    assert(buf_readable(&b) == 0);

    http_request_reset(&req);
    buf_free(&b);
}

int main(void) {
    test_simple_get();
    test_fragmented_post();
    test_missing_host_http11();
    test_pipelined_requests();
    printf("[PASS] test_http_parser\n");
    return 0;
}
