// OS Assignment: A Shared File System
// Group: 4
// Members: Liya Haziqah Binti Mohamad Hafiz (1002371688), Efi Suzette Dicken (1301852270),
//          Cheryl Waston (1002268149), Raghd Mohammed Mahyoub (1002268809)
// Date: 2026-12-03
// Purpose: Run the MiniFAT workload and report file fragmentation.

#include "MiniFAT.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(const char *operation) {
    fprintf(stderr, "%s failed (fsErrno=%d)\n", operation, fsErrno);
    exit(EXIT_FAILURE);
}

static void require_result(int actual, int expected, const char *operation) {
    if (actual != expected) {
        fail(operation);
    }
}

static void expect_error(int actual, FsError_t expected_error, const char *operation) {
    if (actual != -1 || fsErrno != (int)expected_error) {
        fprintf(stderr, "%s: expected -1 with fsErrno=%d, got %d with fsErrno=%d\n",
                operation, expected_error, actual, fsErrno);
        exit(EXIT_FAILURE);
    }
}

static void write_file(char *name, int cluster_count, char fill_byte) {
    char data[MAX_FILE_CLUSTERS * SECTOR_SIZE];
    int byte_count = cluster_count * SECTOR_SIZE;

    /* A simple repeated pattern makes each test file's contents predictable. */
    memset(data, fill_byte, (size_t)byte_count);

    require_result(F_Create(name), 0, "F_Create");

    int fd = F_Open(name);
    if (fd < 0) {
        fail("F_Open");
    }

    /* One write fills exactly the requested number of clusters. */
    require_result(F_Write(fd, data, byte_count), byte_count, "F_Write");
    require_result(F_Close(fd), 0, "F_Close");
}

/* Read a FAT entry directly so this inspection does not add reads to trace.txt. */
static int read_fat_entry(int cluster, int32_t *value_out) {
    int sector = FAT_START_SECTOR + cluster / ENTRIES_PER_FAT_SECTOR;
    int slot = cluster % ENTRIES_PER_FAT_SECTOR;
    char sector_buf[SECTOR_SIZE];

    if (Disk_Read(sector, sector_buf) < 0) {
        fprintf(stderr, "Disk_Read failed while inspecting cluster %d\n", cluster);
        return -1;
    }

    memcpy(value_out,
           sector_buf + slot * (int)sizeof(int32_t),
           sizeof(int32_t));
    return 0;
}

static int count_fragments(const DirEntry *file) {
    if (file->first_cluster == FAT_EOF) {
        return 0; /* Empty files have no allocated clusters. */
    }

    int cluster = file->first_cluster;
    int previous = -1;
    int visited = 0;
    int fragments = 0;

    while (cluster != FAT_EOF) {
        int32_t next;

        /* These checks catch a bad link or a cycle before we loop forever. */
        if (cluster <= 0 || cluster >= NUM_DATA_CLUSTERS ||
            visited >= MAX_FILE_CLUSTERS) {
            fprintf(stderr, "Invalid FAT chain for file %s\n", file->name);
            exit(EXIT_FAILURE);
        }

        /* A fragment starts when the next cluster is not physically adjacent. */
        if (previous < 0 || abs(cluster - previous) != 1) {
            fragments++;
        }

        if (read_fat_entry(cluster, &next) < 0) {
            exit(EXIT_FAILURE);
        }

        previous = cluster;
        cluster = next;
        visited++;
    }

    /* Compare the chain length with the number of clusters implied by file size. */
    int expected_clusters = (file->size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    if (visited != expected_clusters) {
        fprintf(stderr, "Cluster count does not match file size for %s\n",
                file->name);
        exit(EXIT_FAILURE);
    }

    return fragments;
}

static void print_fragment_table(void) {
    DirEntry files[MAX_FILES];
    int file_count = F_List((char *)files, (int)sizeof(files));

    if (file_count < 0) {
        fail("F_List");
    }

    printf("%-8s %10s %12s\n", "File", "Size (bytes)", "Fragments");
    for (int i = 0; i < file_count; i++) {
        printf("%-8s %10d %12d\n",
               files[i].name,
               files[i].size,
               count_fragments(&files[i]));
    }
}

static void test_read_across_clusters(void) {
    char input[700];
    char output[700];
    for (int i = 0; i < (int)sizeof(input); i++) {
        input[i] = (char)(i % 127);
    }

    require_result(F_Create("readtest"), 0, "F_Create readtest");
    int fd = F_Open("readtest");
    if (fd < 0) {
        fail("F_Open readtest for write");
    }
    require_result(F_Write(fd, input, (int)sizeof(input)), (int)sizeof(input),
                   "F_Write readtest");
    require_result(F_Close(fd), 0, "F_Close readtest after write");

    /* Reopening resets the descriptor pointer so the full file can be checked. */
    fd = F_Open("readtest");
    if (fd < 0) {
        fail("F_Open readtest for read");
    }

    /* The first call crosses the 512-byte boundary; the second reaches EOF. */
    require_result(F_Read(fd, output, 513), 513, "F_Read first chunk");
    require_result(F_Read(fd, output + 513, 300), 187, "F_Read short read at EOF");
    if (memcmp(input, output, sizeof(input)) != 0) {
        fprintf(stderr, "F_Read returned data different from what was written\n");
        exit(EXIT_FAILURE);
    }

    /* Reads at EOF should keep returning zero. */
    require_result(F_Read(fd, output, 1), 0, "F_Read at EOF");
    require_result(F_Read(fd, output, 1), 0, "F_Read repeated EOF");
    require_result(F_Close(fd), 0, "F_Close readtest after read");
    require_result(F_Delete("readtest"), 0, "F_Delete readtest");
}

static void fill_fat_for_no_space_test(void) {
    char sector_buf[SECTOR_SIZE];

    /* Artificially mark every real cluster occupied to reach E_NO_SPACE. */
    for (int fat_sector = 0; fat_sector < FAT_NUM_SECTORS; fat_sector++) {
        int32_t entries[ENTRIES_PER_FAT_SECTOR];
        for (int slot = 0; slot < ENTRIES_PER_FAT_SECTOR; slot++) {
            int cluster = fat_sector * ENTRIES_PER_FAT_SECTOR + slot;
            entries[slot] = (cluster < NUM_DATA_CLUSTERS) ? FAT_EOF : FAT_FREE;
        }
        memcpy(sector_buf, entries, sizeof(sector_buf));

        /* This raw write is test setup only; MiniFAT itself still uses Trace_Write. */
        if (Disk_Write(FAT_START_SECTOR + fat_sector, sector_buf) < 0) {
            fprintf(stderr, "Disk_Write failed while filling FAT for no-space test\n");
            exit(EXIT_FAILURE);
        }
    }
}

static void run_api_checks(char *diskfile) {
    char too_long_name[MAX_FILENAME_LEN + 1];
    char one_byte = 'X';
    char too_big_data[MAX_FILE_SIZE];
    char tiny_list_buffer[1];

    /* These calls check errors that occur before a disk is mounted. */
    expect_error(FS_Unmount(), E_GENERAL, "FS_Unmount before mount");
    expect_error(FS_Mount(NULL, FIRST_FIT), E_GENERAL, "FS_Mount with NULL path");
    expect_error(FS_Mount(diskfile, 99), E_GENERAL, "FS_Mount with invalid policy");
    expect_error(FS_FreeClusters(), E_GENERAL, "FS_FreeClusters before mount");

    if (remove(diskfile) != 0 && errno != ENOENT) {
        perror("Could not remove old API-check disk image");
        exit(EXIT_FAILURE);
    }
    if (FS_Mount(diskfile, FIRST_FIT) < 0) {
        fail("FS_Mount for API checks");
    }

    /* Mounting an already mounted file system is rejected. */
    expect_error(FS_Mount(diskfile, FIRST_FIT), E_GENERAL, "FS_Mount twice");

    /* Check the file-read path with data that spans more than one cluster. */
    test_read_across_clusters();

    /* Invalid and duplicate names must not create directory entries. */
    expect_error(F_Create(""), E_NAME_INVALID, "F_Create empty name");
    expect_error(F_Create("bad/name"), E_NAME_INVALID, "F_Create illegal name");
    memset(too_long_name, 'a', MAX_FILENAME_LEN);
    too_long_name[MAX_FILENAME_LEN] = '\0';
    expect_error(F_Create(too_long_name), E_NAME_INVALID, "F_Create long name");
    require_result(F_Create("duplicate"), 0, "F_Create duplicate first");
    expect_error(F_Create("duplicate"), E_EXISTS, "F_Create duplicate second");
    require_result(F_Delete("duplicate"), 0, "F_Delete duplicate test file");

    expect_error(F_Open("missing"), E_NOT_FOUND, "F_Open missing file");
    expect_error(F_Delete("missing"), E_NOT_FOUND, "F_Delete missing file");

    /* Invalid descriptors are checked independently by each descriptor API. */
    expect_error(F_Read(-1, &one_byte, 1), E_BAD_FD, "F_Read bad descriptor");
    expect_error(F_Write(-1, &one_byte, 1), E_BAD_FD, "F_Write bad descriptor");
    expect_error(F_Close(-1), E_BAD_FD, "F_Close bad descriptor");

    require_result(F_Create("openme"), 0, "F_Create openme");
    int descriptors[MAX_OPEN];
    for (int i = 0; i < MAX_OPEN; i++) {
        descriptors[i] = F_Open("openme");
        if (descriptors[i] < 0) {
            fail("F_Open while filling open-file table");
        }
    }
    expect_error(F_Open("openme"), E_TOO_MANY_OPEN, "F_Open table full");
    for (int i = 0; i < MAX_OPEN; i++) {
        require_result(F_Close(descriptors[i]), 0, "F_Close openme descriptor");
    }
    require_result(F_Delete("openme"), 0, "F_Delete openme");

    /* An open file cannot be deleted until its descriptor has been closed. */
    require_result(F_Create("held"), 0, "F_Create held");
    int held_fd = F_Open("held");
    if (held_fd < 0) {
        fail("F_Open held");
    }
    expect_error(F_Delete("held"), E_FILE_IN_USE, "F_Delete open file");
    require_result(F_Close(held_fd), 0, "F_Close held");
    require_result(F_Delete("held"), 0, "F_Delete held after close");

    /* Fill all 64 directory slots to check E_DIR_FULL and a short F_List buffer. */
    for (int i = 0; i < MAX_FILES; i++) {
        char name[MAX_FILENAME_LEN];
        snprintf(name, sizeof(name), "d%02d", i);
        require_result(F_Create(name), 0, "F_Create directory-fill file");
    }
    expect_error(F_Create("overflow"), E_DIR_FULL, "F_Create full directory");
    expect_error(F_List(tiny_list_buffer, sizeof(tiny_list_buffer)),
                 E_BUFFER_TOO_SMALL, "F_List small buffer");

    /* Grow one file to its limit, then try one byte beyond the allowed size. */
    memset(too_big_data, 'T', sizeof(too_big_data));
    int large_fd = F_Open("d00");
    if (large_fd < 0) {
        fail("F_Open d00 for size-limit test");
    }
    require_result(F_Write(large_fd, too_big_data, sizeof(too_big_data)),
                   MAX_FILE_SIZE, "F_Write maximum-size file");
    expect_error(F_Write(large_fd, &one_byte, 1), E_FILE_TOO_BIG,
                 "F_Write beyond maximum size");
    require_result(F_Close(large_fd), 0, "F_Close maximum-size file");

    /* Disk capacity exceeds the legal workload, so force a full FAT for this case. */
    fill_fat_for_no_space_test();
    int no_space_fd = F_Open("d01");
    if (no_space_fd < 0) {
        fail("F_Open d01 for no-space test");
    }
    expect_error(F_Write(no_space_fd, &one_byte, 1), E_NO_SPACE,
                 "F_Write with no free clusters");
    require_result(F_Close(no_space_fd), 0, "F_Close no-space file");

    if (FS_Unmount() < 0) {
        fail("FS_Unmount after API checks");
    }
    expect_error(FS_Unmount(), E_GENERAL, "FS_Unmount after unmount");
}

static void run_workload(int policy, char *policy_name, char *diskfile) {
    static char *file_names[] = {
        "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8"
    };
    static int cluster_counts[] = {3, 5, 2, 6, 4, 3, 5, 2};

    /* Start each policy with a new test disk so old files cannot affect results. */
    if (remove(diskfile) != 0 && errno != ENOENT) {
        perror("Could not remove old test disk image");
        exit(EXIT_FAILURE);
    }

    if (FS_Mount(diskfile, policy) < 0) {
        fail("FS_Mount");
    }

    printf("\n%s allocation results\n", policy_name);

    /* Create f1-f8 in the order and sizes specified in the assignment. */
    for (int i = 0; i < 8; i++) {
        write_file(file_names[i], cluster_counts[i], (char)('A' + i));
    }

    require_result(F_Delete("f2"), 0, "F_Delete f2");
    require_result(F_Delete("f4"), 0, "F_Delete f4");
    require_result(F_Delete("f6"), 0, "F_Delete f6");

    /* These later allocations show how each policy uses the freed clusters. */
    write_file("g1", 7, 'G');
    write_file("g2", 4, 'H');

    print_fragment_table();

    if (FS_Unmount() < 0) {
        fail("FS_Unmount");
    }
}

int main(void) {
    /* Run API checks separately so their sector accesses do not pollute the workload trace. */
    run_api_checks("part_a_api_checks.disk");

    /* Keep one trace containing only the required workload under both policies. */
    if (remove("trace.txt") != 0 && errno != ENOENT) {
        perror("Could not reset trace.txt");
        return EXIT_FAILURE;
    }

    run_workload(FIRST_FIT, "First-fit", "part_a_first_fit.disk");
    run_workload(NEXT_FIT, "Next-fit", "part_a_next_fit.disk");

    printf("\nSector accesses from both runs were recorded in trace.txt\n");
    return EXIT_SUCCESS;
}
