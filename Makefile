CC := gcc
AR := ar

CFLAGS := -std=c11 -Wall -Wextra -Werror -O2
CPPFLAGS :=

TARGET_LIB := libring_buffer.a
TARGET_TEST := test_ringbuf

LIB_SRCS := ring_buffer.c
LIB_OBJS := $(LIB_SRCS:.c=.o)

TEST_SRCS := test_main.c
TEST_OBJS := $(TEST_SRCS:.c=.o)

.PHONY: all lib test run clean

all: lib test

lib: $(TARGET_LIB)

$(TARGET_LIB): $(LIB_OBJS)
	$(AR) rcs $@ $^

test: $(TARGET_TEST)

$(TARGET_TEST): $(TEST_OBJS) $(LIB_OBJS)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(TEST_OBJS) $(LIB_OBJS)

%.o: %.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

run: $(TARGET_TEST)
	./$(TARGET_TEST)

clean:
	rm -f $(LIB_OBJS) $(TEST_OBJS) $(TARGET_LIB) $(TARGET_TEST)
