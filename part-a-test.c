/*
 * Group: 4
 * Members: Efi, Cheryl, Raghd, Liya
 * Date: 2026-12-03
 * Purpose: Run the MiniFAT workload and report file fragmentation.
 */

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
    /* Keep one trace containing the disk accesses from both policy runs. */
    if (remove("trace.txt") != 0 && errno != ENOENT) {
        perror("Could not reset trace.txt");
        return EXIT_FAILURE;
    }

    run_workload(FIRST_FIT, "First-fit", "part_a_first_fit.disk");
    run_workload(NEXT_FIT, "Next-fit", "part_a_next_fit.disk");

    printf("\nSector accesses from both runs were recorded in trace.txt\n");
    return EXIT_SUCCESS;
}
