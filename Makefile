CC      := gcc
CFLAGS_COMMON := -std=c11 -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE -Wall -Wextra -Werror -pedantic -Iinclude
LDFLAGS := -pthread

BUILD_DIR := build
SRC_DIR   := src
TEST_DIR  := tests

SRCS := $(wildcard $(SRC_DIR)/*.c)
OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/obj/%.o,$(SRCS))
OBJS_NO_MAIN := $(filter-out $(BUILD_DIR)/obj/main.o,$(OBJS))

TARGET := $(BUILD_DIR)/http-server

.PHONY: all release debug test test-unit test-integration bench clean

all: release

release: CFLAGS := $(CFLAGS_COMMON) -O2
release: $(TARGET)

debug: CFLAGS := $(CFLAGS_COMMON) -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer
debug: LDFLAGS += -fsanitize=address,undefined
debug: $(TARGET)

$(TARGET): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)

$(BUILD_DIR)/obj/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# Unit test binaries (always built with ASan + UBSan)
UNIT_CFLAGS := $(CFLAGS_COMMON) -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer
UNIT_LDFLAGS := -pthread -fsanitize=address,undefined

$(BUILD_DIR)/tests/test_buffer: $(TEST_DIR)/test_buffer.c $(SRC_DIR)/buffer.c $(SRC_DIR)/logger.c
	@mkdir -p $(dir $@)
	$(CC) $(UNIT_CFLAGS) $^ -o $@ $(UNIT_LDFLAGS)

$(BUILD_DIR)/tests/test_http_parser: $(TEST_DIR)/test_http_parser.c $(SRC_DIR)/http_parser.c $(SRC_DIR)/buffer.c $(SRC_DIR)/logger.c
	@mkdir -p $(dir $@)
	$(CC) $(UNIT_CFLAGS) $^ -o $@ $(UNIT_LDFLAGS)

$(BUILD_DIR)/tests/test_router: $(TEST_DIR)/test_router.c $(SRC_DIR)/router.c $(SRC_DIR)/http_response.c $(SRC_DIR)/http_parser.c $(SRC_DIR)/buffer.c $(SRC_DIR)/logger.c
	@mkdir -p $(dir $@)
	$(CC) $(UNIT_CFLAGS) $^ -o $@ $(UNIT_LDFLAGS)

test-unit: $(BUILD_DIR)/tests/test_buffer $(BUILD_DIR)/tests/test_http_parser $(BUILD_DIR)/tests/test_router
	./$(BUILD_DIR)/tests/test_buffer
	./$(BUILD_DIR)/tests/test_http_parser
	./$(BUILD_DIR)/tests/test_router

test-integration: debug
	python3 $(TEST_DIR)/integration_test.py

test: test-unit test-integration

bench: release
	python3 $(TEST_DIR)/bench.py

clean:
	rm -rf $(BUILD_DIR)
