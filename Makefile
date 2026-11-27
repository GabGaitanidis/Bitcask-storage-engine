CC = gcc
CFLAGS = -Wall -Wextra -std=c11 -Iinclude
ASAN_FLAGS = -g -fsanitize=address,undefined -fno-omit-frame-pointer

SRCS = $(wildcard src/*.c)
TEST_SRC = tests/main.c
TARGET = bitcask_test

.PHONY: all test asan clean

all: $(TARGET)

$(TARGET): $(SRCS) $(TEST_SRC)
	$(CC) $(CFLAGS) -O2 $(SRCS) $(TEST_SRC) -o $(TARGET)

asan: $(SRCS) $(TEST_SRC)
	$(CC) $(CFLAGS) $(ASAN_FLAGS) $(SRCS) $(TEST_SRC) -o $(TARGET)

test: asan
	rm -rf ./test_db
	./$(TARGET)
	rm -rf ./test_db

clean:
	rm -rf $(TARGET) *.dSYM ./test_db
