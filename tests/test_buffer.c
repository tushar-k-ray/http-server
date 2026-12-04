#include "buffer.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_basic_append_and_consume(void) {
    buffer_t b;
    assert(buf_init(&b, 16, 128));
    assert(buf_readable(&b) == 0);

    assert(buf_append_str(&b, "Hello, "));
    assert(buf_append_str(&b, "World!\r\n"));
    assert(buf_readable(&b) == 15);
    assert(buf_find_crlf(&b) == 13);

    buf_consume(&b, 7);
    assert(buf_readable(&b) == 8);
    assert(memcmp(buf_read_ptr(&b), "World!\r\n", 8) == 0);

    buf_compact(&b);
    assert(b.read_idx == 0);
    assert(buf_readable(&b) == 8);

    buf_free(&b);
}

static void test_growth_and_max_cap(void) {
    buffer_t b;
    assert(buf_init(&b, 8, 32));

    char data[24];
    memset(data, 'A', sizeof(data));
    assert(buf_append(&b, data, sizeof(data)));
    assert(buf_readable(&b) == 24);
    assert(b.capacity == 32);

    /* Exceeding max_capacity (32) must fail gracefully */
    assert(!buf_append(&b, "123456789", 9));
    assert(buf_readable(&b) == 24);

    buf_free(&b);
}

static void test_appendf(void) {
    buffer_t b;
    assert(buf_init(&b, 8, 256));
    assert(buf_appendf(&b, "status=%d msg=%s", 200, "OK"));
    assert(buf_readable(&b) == 17);
    assert(memcmp(buf_read_ptr(&b), "status=200 msg=OK", 17) == 0);
    buf_free(&b);
}

int main(void) {
    test_basic_append_and_consume();
    test_growth_and_max_cap();
    test_appendf();
    printf("[PASS] test_buffer\n");
    return 0;
}
