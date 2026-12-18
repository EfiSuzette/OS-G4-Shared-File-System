# OS Assignment: A Shared File System
# Group: 4
# Members: Liya Haziqah Binti Mohamad Hafiz (1002371688), Efi Suzette Dicken (1301852270),
#          Cheryl Waston (1002268149), Raghd Mohammed Mahyoub (1002268809)
# Date: 03/12/2026
# File purpose: Makefile for building the project

# specify the compiler and flags
CC = gcc

# compiler flags:
# -D_POSIX_C_SOURCE=200809L: enable POSIX.1-2008 standard functions
# -std=c11: use the C11 language standard
# -Wall-Wextra -pedantic: enable standard, extra, and strict ISO C compiler warnings
# -g: include debugging symbols for tools like gdb
CFLAGS = -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -pedantic -g

# C preprocessor flags:
# -I.: tell compiler to look into the current directory (.) for header files
CPPFLAGS = -I.

# define project directories, output executable name, and source/header file lists
LIBDISK_DIR = LibDisk
TARGET = part-a-test
SOURCES = part-a-test.c MiniFAT.c $(LIBDISK_DIR)/LibDisk.c
HEADERS = MiniFAT.h $(LIBDISK_DIR)/LibDisk.h

# declare targets that do not represent actual output files
# this prevents conflicts if files named 'all', 'run', or 'clean' exist in the directory
.PHONY: all run clean

# default target executed when 'make' is run without arguments
# builds the main executable
all: $(TARGET) fsserver fsclient disksched

# build rule for the target executable
# runs if any source or header file has been modified
$(TARGET): $(SOURCES) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SOURCES)

# build rule for Part C file-sharing server
fsserver: fsserver.c MiniFAT.c $(LIBDISK_DIR)/LibDisk.c $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o fsserver fsserver.c MiniFAT.c $(LIBDISK_DIR)/LibDisk.c

# build rule for Part C file-sharing client
fsclient: fsclient.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o fsclient fsclient.c
# convenience target to build if needed and immediately execute the compiled program
run: $(TARGET)
	./$(TARGET)

# cleanup target to remove the compiled binary and generated virtual disk test files
clean:
	rm -f $(TARGET) part_a_api_checks.disk part_a_first_fit.disk part_a_next_fit.disk disksched

# example usage:
# to build the project, run:
#   make
# to run the compiled program, run:
#   make run
# to clean up generated files, run:
#   make clean

layout: layout.c MiniFAT.c MiniFAT.h LibDisk/LibDisk.c
	gcc -I. -std=c11 -Wall -Wextra -g -o layout layout.c MiniFAT.c LibDisk/LibDisk.c

run-layout: layout
	./layout part_a_first_fit.disk
	./layout part_a_next_fit.disk


# Build rule for Part B2 disk scheduling
disksched: disksched.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o disksched disksched.c

# Run the disk scheduling simulator
run-disksched: disksched
	./disksched
