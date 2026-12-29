CC      := gcc
CFLAGS_COMMON := -std=c11 -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE -Wall -Wextra -Werror -pedantic -Iinclude
LDFLAGS := -pthread
SANITIZERS := -fsanitize=address,undefined
RELEASE_CFLAGS := $(CFLAGS_COMMON) -O2
DEBUG_CFLAGS := $(CFLAGS_COMMON) -g -O1 $(SANITIZERS) -fno-omit-frame-pointer

BUILD_DIR := build
SRC_DIR   := src
TEST_DIR  := tests

SRCS := $(wildcard $(SRC_DIR)/*.c)
RELEASE_OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/release/%.o,$(SRCS))
DEBUG_OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/debug/%.o,$(SRCS))

RELEASE_TARGET := $(BUILD_DIR)/http-server
DEBUG_TARGET := $(BUILD_DIR)/debug/http-server

.PHONY: all release debug test test-unit test-integration bench clean

all: release

release: $(RELEASE_TARGET)

debug: $(DEBUG_TARGET)

$(RELEASE_TARGET): $(RELEASE_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $^ -o $@ $(LDFLAGS)

$(DEBUG_TARGET): $(DEBUG_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $^ -o $@ $(LDFLAGS) $(SANITIZERS)

$(BUILD_DIR)/release/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(RELEASE_CFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/debug/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(DEBUG_CFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

# Unit test binaries (always built with ASan + UBSan)
$(BUILD_DIR)/tests/test_buffer: $(TEST_DIR)/test_buffer.c $(SRC_DIR)/buffer.c $(SRC_DIR)/logger.c
	@mkdir -p $(dir $@)
	$(CC) $(DEBUG_CFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD_DIR)/tests/test_http_parser: $(TEST_DIR)/test_http_parser.c $(SRC_DIR)/http_parser.c $(SRC_DIR)/buffer.c $(SRC_DIR)/logger.c
	@mkdir -p $(dir $@)
	$(CC) $(DEBUG_CFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD_DIR)/tests/test_router: $(TEST_DIR)/test_router.c $(SRC_DIR)/router.c $(SRC_DIR)/http_response.c $(SRC_DIR)/http_parser.c $(SRC_DIR)/buffer.c $(SRC_DIR)/logger.c
	@mkdir -p $(dir $@)
	$(CC) $(DEBUG_CFLAGS) $^ -o $@ $(LDFLAGS)

test-unit: $(BUILD_DIR)/tests/test_buffer $(BUILD_DIR)/tests/test_http_parser $(BUILD_DIR)/tests/test_router
	$(BUILD_DIR)/tests/test_buffer
	$(BUILD_DIR)/tests/test_http_parser
	$(BUILD_DIR)/tests/test_router

test-integration: $(DEBUG_TARGET)
	HTTP_SERVER_BIN="$(abspath $(DEBUG_TARGET))" python3 $(TEST_DIR)/integration_test.py

test: test-unit test-integration

bench: $(RELEASE_TARGET)
	HTTP_SERVER_BIN="$(abspath $(RELEASE_TARGET))" python3 $(TEST_DIR)/bench.py

clean:
	rm -rf $(BUILD_DIR)

-include $(RELEASE_OBJS:.o=.d) $(DEBUG_OBJS:.o=.d)
