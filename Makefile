CC = gcc
CFLAGS = -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -pedantic -g
CPPFLAGS = -I.

LIBDISK_DIR = LibDisk
TARGET = part-a-test
SOURCES = part-a-test.c MiniFAT.c $(LIBDISK_DIR)/LibDisk.c
HEADERS = MiniFAT.h $(LIBDISK_DIR)/LibDisk.h

.PHONY: all run clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SOURCES)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET) part_a_first_fit.disk part_a_next_fit.disk
