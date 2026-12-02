CC      := gcc
CFLAGS  := -Wall -Wextra -std=c17 -O2 -Isrc
LDFLAGS := -lpthread
TARGET  := simulador

SRCS    := $(wildcard src/*.c)
OBJS    := $(patsubst src/%.c,build/%.o,$(SRCS))

.PHONY: all clean run test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

build/%.o: src/%.c
	@mkdir -p build
	$(CC) $(CFLAGS) -c -o $@ $<

test: build/disk.o tests/test_disk.c
	$(CC) $(CFLAGS) -o build/test_disk tests/test_disk.c build/disk.o $(LDFLAGS)
	./build/test_disk

clean:
	rm -rf build $(TARGET)

run: $(TARGET)
	./$(TARGET)
