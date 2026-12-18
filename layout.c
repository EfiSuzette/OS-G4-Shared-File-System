// OS Assignment: A Shared File System
// Group: 4
// Members: Liya Haziqah Binti Mohamad Hafiz (1002371688), Efi Suzette Dicken (1301852270),
//          Cheryl Waston (1002268149), Raghd Mohammed Mahyoub (1002268809)
// Date: 15/12/2026
// Part: B1 - Disk layout program
// File purpose: Opens a MiniFAT disk image (read-only) and prints a labelled
//               layout of the disk: the on-disk regions, the superblock, each
//               file's cluster chain and fragments, and a cluster map of the
//               data region.
//
// Usage: ./layout <disk image>
//   e.g. ./layout part_a_first_fit.disk

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "MiniFAT.h"

#define MAP_WIDTH     64      /* clusters shown per row of the map */
#define FREE_MARK     '.'

/* One label character per directory slot (MAX_FILES = 64) */
static const char LABELS[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789#@";

static int32_t  fat[FAT_NUM_SECTORS * ENTRIES_PER_FAT_SECTOR];
static DirEntry dir[MAX_FILES];
static int      owner[NUM_DATA_CLUSTERS];   /* -1 = free, else directory index */

/* Reads one sector from the loaded image, exiting on failure. */
static void read_sector(int sector, char *buf)
{
    if (Disk_Read(sector, buf) != 0) {
        fprintf(stderr, "Error: could not read sector %d\n", sector);
        exit(1);
    }
}

/* A directory slot is in use when its name is not empty. */
static int entry_used(const DirEntry *e)
{
    return e->name[0] != '\0';
}

/* Prints a file's clusters as runs, e.g. "0-2, 10-11". */
static void print_runs(int idx)
{
    int c = dir[idx].first_cluster;
    int start = -1, prev = -1, steps = 0, first = 1;

    while (c >= 0 && c < NUM_DATA_CLUSTERS && steps <= MAX_FILE_CLUSTERS) {
        if (start < 0) {
            start = c;
        } else if (c != prev + 1) {
            printf("%s%d", first ? "" : ", ", start);
            if (prev != start) printf("-%d", prev);
            first = 0;
            start = c;
        }
        prev = c;
        c = fat[c];
        steps++;
    }
    if (start >= 0) {
        printf("%s%d", first ? "" : ", ", start);
        if (prev != start) printf("-%d", prev);
    } else {
        printf("(none)");
    }
}

int main(int argc, char *argv[])
{
    char buf[SECTOR_SIZE];
    Superblock sb;
    int i, s, used_files = 0, used_clusters = 0, last_used = -1, problems = 0;

    if (argc != 2) {
        fprintf(stderr, "Usage: %s <disk image>\n", argv[0]);
        return 1;
    }

    if (Disk_Init() != 0 || Disk_Load(argv[1]) != 0) {
        fprintf(stderr, "Error: could not load disk image '%s'\n", argv[1]);
        return 1;
    }

    /* ---- Superblock ---- */
    read_sector(SUPERBLOCK_SECTOR, buf);
    memcpy(&sb, buf, sizeof(sb));

    /* ---- FAT ---- */
    for (s = 0; s < FAT_NUM_SECTORS; s++) {
        read_sector(FAT_START_SECTOR + s, buf);
        memcpy(&fat[s * ENTRIES_PER_FAT_SECTOR], buf, SECTOR_SIZE);
    }

    /* ---- Root directory ---- */
    for (s = 0; s < ROOT_DIR_SECTORS; s++) {
        read_sector(ROOT_DIR_START + s, buf);
        memcpy(&dir[s * DIR_ENTRIES_PER_SECTOR], buf,
               DIR_ENTRIES_PER_SECTOR * sizeof(DirEntry));
    }

    printf("==============================================================\n");
    printf(" MiniFAT disk layout: %s\n", argv[1]);
    printf("==============================================================\n\n");

    /* ---- Region table ---- */
    printf("Disk regions (sector size %d bytes, %d sectors)\n", SECTOR_SIZE,
           DATA_START_SECTOR + NUM_DATA_CLUSTERS);
    printf("  %-12s sectors %5d - %-5d (%d sector)\n", "Superblock",
           SUPERBLOCK_SECTOR, SUPERBLOCK_SECTOR, 1);
    printf("  %-12s sectors %5d - %-5d (%d sectors, %d entries)\n", "FAT",
           FAT_START_SECTOR, FAT_START_SECTOR + FAT_NUM_SECTORS - 1,
           FAT_NUM_SECTORS, FAT_NUM_SECTORS * ENTRIES_PER_FAT_SECTOR);
    printf("  %-12s sectors %5d - %-5d (%d sectors, %d entries)\n", "Root dir",
           ROOT_DIR_START, ROOT_DIR_START + ROOT_DIR_SECTORS - 1,
           ROOT_DIR_SECTORS, MAX_FILES);
    printf("  %-12s sectors %5d - %-5d (%d clusters, 1 sector each)\n\n", "Data",
           DATA_START_SECTOR, DATA_START_SECTOR + NUM_DATA_CLUSTERS - 1,
           NUM_DATA_CLUSTERS);

    printf("Superblock\n");
    printf("  magic          0x%08X %s\n", (unsigned)sb.magic,
           sb.magic == MINIFAT_MAGIC ? "(valid MiniFAT)" : "(INVALID)");
    printf("  total_clusters %d\n\n", sb.total_clusters);
    if (sb.magic != MINIFAT_MAGIC) problems++;

    /* ---- Walk each file's chain to mark owners ---- */
    for (i = 0; i < NUM_DATA_CLUSTERS; i++) owner[i] = -1;

    printf("Files\n");
    printf("  %-3s %-24s %8s %9s %10s  %s\n",
           "Lbl", "Name", "Bytes", "Clusters", "Fragments", "Cluster runs (sector = 83 + cluster)");

    for (i = 0; i < MAX_FILES; i++) {
        int c, prev = -2, count = 0, frags = 0, expected;

        if (!entry_used(&dir[i])) continue;
        used_files++;

        c = dir[i].first_cluster;
        while (c != FAT_EOF && count <= MAX_FILE_CLUSTERS) {
            if (c < 0 || c >= NUM_DATA_CLUSTERS) {
                printf("  ! %s: cluster %d is out of range\n", dir[i].name, c);
                problems++;
                break;
            }
            if (owner[c] != -1) {
                printf("  ! %s: cluster %d already belongs to %s\n",
                       dir[i].name, c, dir[owner[c]].name);
                problems++;
                break;
            }
            owner[c] = i;
            if (c != prev + 1) frags++;
            if (c > last_used) last_used = c;
            prev = c;
            count++;
            c = fat[c];
        }
        used_clusters += count;

        printf("  %-3c %-24.23s %8d %9d %10d  ", LABELS[i], dir[i].name,
               dir[i].size, count, frags);
        print_runs(i);
        printf("\n");

        expected = (dir[i].size + SECTOR_SIZE - 1) / SECTOR_SIZE;
        if (expected != count) {
            printf("  ! %s: size needs %d clusters but chain has %d\n",
                   dir[i].name, expected, count);
            problems++;
        }
    }
    if (used_files == 0) printf("  (no files)\n");

    /* ---- FAT entries marked used but owned by no file ---- */
    /* Cluster 0 is reserved by MiniFAT: a FAT value of 0 means FAT_FREE,
       so cluster 0 can never be a "next" link and is never given to a file. */
    for (i = 1; i < NUM_DATA_CLUSTERS; i++) {
        if (fat[i] != FAT_FREE && owner[i] == -1) {
            printf("  ! cluster %d is marked used in the FAT but no file owns it\n", i);
            problems++;
        }
    }

    printf("\nUsage: %d/%d directory entries, %d used clusters, 1 reserved (cluster 0), "
           "%d free clusters\n\n",
           used_files, MAX_FILES, used_clusters, NUM_DATA_CLUSTERS - used_clusters - 1);

    /* ---- Cluster map ---- */
    {
        int shown = ((last_used + 1 + MAP_WIDTH - 1) / MAP_WIDTH) * MAP_WIDTH;
        if (shown < MAP_WIDTH) shown = MAP_WIDTH;
        if (shown > NUM_DATA_CLUSTERS) shown = NUM_DATA_CLUSTERS;

        printf("Data region cluster map (%c = free, * = reserved cluster 0, letters = files above)\n",
               FREE_MARK);
        for (i = 0; i < shown; i++) {
            if (i % MAP_WIDTH == 0) printf("  %5d-%-5d |", i, i + MAP_WIDTH - 1);
            if (i == 0 && owner[0] == -1) putchar('*');
            else putchar(owner[i] == -1 ? FREE_MARK : LABELS[owner[i]]);
            if (i % MAP_WIDTH == MAP_WIDTH - 1 || i == shown - 1) printf("|\n");
        }
        if (shown < NUM_DATA_CLUSTERS)
            printf("  %5d-%-5d  all free\n", shown, NUM_DATA_CLUSTERS - 1);
    }

    printf("\n%s\n", problems ? "Consistency check: problems found (see ! lines)"
                              : "Consistency check: OK");
    return problems ? 2 : 0;
}
