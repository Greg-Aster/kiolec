CC ?= cc
AR ?= ar
CFLAGS_CORE ?= -std=c11 -O3 -Wall -Wextra -Werror -Wdouble-promotion -Wshadow -Wstrict-prototypes -Iinclude
CFLAGS_TOOL ?= -std=c11 -O3 -Wall -Wextra -Werror -Iinclude
LDFLAGS ?= -lm

BUILD_DIR ?= build
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
  SHARED_EXT := dylib
  SHARED_FLAGS := -dynamiclib
else
  SHARED_EXT := so
  SHARED_FLAGS := -shared
endif

STATIC_LIB := $(BUILD_DIR)/libkiolec.a
SHARED_LIB := $(BUILD_DIR)/libkiolec.$(SHARED_EXT)
CLI_BIN    := $(BUILD_DIR)/kiolec
TEST_BIN   := $(BUILD_DIR)/test_kiolec

.PHONY: all clean test

all: $(STATIC_LIB) $(SHARED_LIB) $(CLI_BIN) $(TEST_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/kiolec.o: src/kiolec.c include/kiolec.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_CORE) -fPIC -c src/kiolec.c -o $@

$(STATIC_LIB): $(BUILD_DIR)/kiolec.o
	$(AR) rcs $@ $^

$(SHARED_LIB): $(BUILD_DIR)/kiolec.o
	$(CC) $(SHARED_FLAGS) $^ $(LDFLAGS) -o $@

$(CLI_BIN): tools/kiolec_cli.c $(STATIC_LIB) include/kiolec.h
	$(CC) $(CFLAGS_TOOL) tools/kiolec_cli.c $(STATIC_LIB) $(LDFLAGS) -o $@

$(TEST_BIN): tests/test_kiolec.c $(STATIC_LIB) include/kiolec.h
	$(CC) $(CFLAGS_TOOL) tests/test_kiolec.c $(STATIC_LIB) $(LDFLAGS) -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	rm -rf $(BUILD_DIR)
