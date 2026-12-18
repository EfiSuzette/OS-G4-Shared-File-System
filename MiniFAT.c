// OS Assignment: A Shared File System
// Group: 4
// Members: Liya Haziqah Binti Mohamad Hafiz (1002371688), Efi Suzette Dicken (1301852270),
//          Cheryl Waston (1002268149), Raghd Mohammed Mahyoub (1002268809)
// Date: 03/12/2026
// File purpose: Implementation of the MiniFAT file system API (mount, 
//               unmount, create, open, close, delete, list, read, write).

#include "MiniFAT.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>

int fsErrno = E_OK;

static int is_mounted = 0;
static char mounted_diskfile[256];
static int alloc_policy = FIRST_FIT;
static int next_fit_cursor = 1; /* Cluster 0 is reserved so 0 strictly means FAT_FREE */
/* Each open descriptor gets its own file pointer, even if two descriptors name one file. */
static OpenFileEntry open_files[MAX_OPEN];

/* ---------- Trace Wrappers ---------- */

static void log_trace(int sector) {
    FILE *fp = fopen("trace.txt", "a");
    if (fp != NULL) {
        fprintf(fp, "%d\n", sector);
        fclose(fp);
    }
}

int Trace_Read(int sector, char *buf) {
    int ret = Disk_Read(sector, buf);
    if (ret == 0) {
        /* Part B uses this log to see which sectors MiniFAT actually accessed. */
        log_trace(sector);
    }
    return ret;
}

int Trace_Write(int sector, char *buf) {
    int ret = Disk_Write(sector, buf);
    if (ret == 0) {
        log_trace(sector);
    }
    return ret;
}

/* ---------- Internal FAT & Directory Helpers ---------- */

static int cluster_to_sector(int cluster) {
    /* Data cluster numbers are offsets from the first sector in the data region. */
    return DATA_START_SECTOR + cluster;
}

static int fat_get(int cluster, int32_t *out_val) {
    if (cluster < 0 || cluster >= NUM_DATA_CLUSTERS) {
        return -1;
    }
    /* Each FAT sector stores 128 entries, so split the cluster into sector and slot. */
    int fat_sector = FAT_START_SECTOR + (cluster / ENTRIES_PER_FAT_SECTOR);
    int offset = cluster % ENTRIES_PER_FAT_SECTOR;
    char buf[SECTOR_SIZE];

    if (Trace_Read(fat_sector, buf) < 0) {
        return -1;
    }
    int32_t *entries = (int32_t *)buf;
    *out_val = entries[offset];
    return 0;
}

static int fat_set(int cluster, int32_t val) {
    if (cluster < 0 || cluster >= NUM_DATA_CLUSTERS) {
        return -1;
    }
    /* Read-modify-write keeps the other cluster entries in this FAT sector intact. */
    int fat_sector = FAT_START_SECTOR + (cluster / ENTRIES_PER_FAT_SECTOR);
    int offset = cluster % ENTRIES_PER_FAT_SECTOR;
    char buf[SECTOR_SIZE];

    if (Trace_Read(fat_sector, buf) < 0) {
        return -1;
    }
    int32_t *entries = (int32_t *)buf;
    entries[offset] = val;

    if (Trace_Write(fat_sector, buf) < 0) {
        return -1;
    }
    return 0;
}

/* ---------- Mount / Unmount / FreeClusters ---------- */

int FS_Mount(char *diskfile, int policy) {
    if (is_mounted || diskfile == NULL || (policy != FIRST_FIT && policy != NEXT_FIT)) {
        fsErrno = E_GENERAL;
        return -1;
    }

    /* Disk_Load expects the in-memory disk to have been allocated first. */
    if (Disk_Init() < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }

    char buf[SECTOR_SIZE];

    if (access(diskfile, F_OK) == 0) {
        /* Disk file exists: load and verify magic number */
        if (Disk_Load(diskfile) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        if (Trace_Read(SUPERBLOCK_SECTOR, buf) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        Superblock sb;
        memcpy(&sb, buf, sizeof(Superblock));
        /* Reject images from another format or with a different data-region size. */
        if (sb.magic != MINIFAT_MAGIC || sb.total_clusters != NUM_DATA_CLUSTERS) {
            fsErrno = E_GENERAL;
            return -1;
        }
    } else {
        /* New disk: format Superblock, FAT, and Root Directory */
        memset(buf, 0, SECTOR_SIZE);
        Superblock sb;
        sb.magic = MINIFAT_MAGIC;
        sb.total_clusters = NUM_DATA_CLUSTERS;
        memcpy(buf, &sb, sizeof(Superblock));
        if (Trace_Write(SUPERBLOCK_SECTOR, buf) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }

        /* Zero out FAT sectors (0 = FAT_FREE) */
        memset(buf, 0, SECTOR_SIZE);
        for (int s = FAT_START_SECTOR; s < FAT_START_SECTOR + FAT_NUM_SECTORS; s++) {
            if (Trace_Write(s, buf) < 0) {
                fsErrno = E_GENERAL;
                return -1;
            }
        }
        /* Reserve cluster 0 because zero also means a free FAT entry. */
        if (fat_set(0, FAT_EOF) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }

        /* Zero out Root Directory sectors */
        memset(buf, 0, SECTOR_SIZE);
        for (int s = ROOT_DIR_START; s < ROOT_DIR_START + ROOT_DIR_SECTORS; s++) {
            if (Trace_Write(s, buf) < 0) {
                fsErrno = E_GENERAL;
                return -1;
            }
        }
    }

    /* A mount starts with no open descriptors and a fresh next-fit search position. */
    memset(open_files, 0, sizeof(open_files));
    strncpy(mounted_diskfile, diskfile, sizeof(mounted_diskfile) - 1);
    mounted_diskfile[sizeof(mounted_diskfile) - 1] = '\0';
    alloc_policy = policy;
    next_fit_cursor = 1;
    is_mounted = 1;
    fsErrno = E_OK;
    return 0;
}

int FS_Unmount(void) {
    if (!is_mounted) {
        fsErrno = E_GENERAL;
        return -1;
    }
    /* LibDisk keeps sectors in memory, so save the image before unmounting. */
    if (Disk_Save(mounted_diskfile) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }
    memset(open_files, 0, sizeof(open_files));
    is_mounted = 0;
    fsErrno = E_OK;
    return 0;
}

int FS_FreeClusters(void) {
    if (!is_mounted) {
        fsErrno = E_GENERAL;
        return -1;
    }
    int free_count = 0;
    char buf[SECTOR_SIZE];

    for (int s = 0; s < FAT_NUM_SECTORS; s++) {
        if (Trace_Read(FAT_START_SECTOR + s, buf) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        int32_t *entries = (int32_t *)buf;
        for (int i = 0; i < ENTRIES_PER_FAT_SECTOR; i++) {
            int cluster = s * ENTRIES_PER_FAT_SECTOR + i;
            if (cluster >= NUM_DATA_CLUSTERS) {
                break;
            }
            /* The final FAT sector has padding entries that are not real clusters. */
            if (entries[i] == FAT_FREE) {
                free_count++;
            }
        }
    }
    return free_count;
}

/* ---------- Directory & Validation Helpers ---------- */

static int is_valid_name(const char *name) {
    if (name == NULL) {
        return 0;
    }
    size_t len = strlen(name);
    /* One byte is reserved for '\0', and the manual limits the name to 23 characters. */
    if (len == 0 || len >= MAX_FILENAME_LEN) {
        return 0;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!isalnum(c) && c != '.' && c != '-' && c != '_') {
            return 0;
        }
    }
    return 1;
}

static int dir_read_entry(int idx, DirEntry *out) {
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    /* Convert the flat directory index into its sector and entry within that sector. */
    int sector = ROOT_DIR_START + (idx / DIR_ENTRIES_PER_SECTOR);
    int offset = idx % DIR_ENTRIES_PER_SECTOR;
    char buf[SECTOR_SIZE];

    if (Trace_Read(sector, buf) < 0) {
        return -1;
    }
    DirEntry *entries = (DirEntry *)buf;
    *out = entries[offset];
    return 0;
}

static int dir_write_entry(int idx, const DirEntry *in) {
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    int sector = ROOT_DIR_START + (idx / DIR_ENTRIES_PER_SECTOR);
    int offset = idx % DIR_ENTRIES_PER_SECTOR;
    char buf[SECTOR_SIZE];

    /* Keep the other 15 directory entries in this sector when replacing one entry. */
    if (Trace_Read(sector, buf) < 0) {
        return -1;
    }
    DirEntry *entries = (DirEntry *)buf;
    entries[offset] = *in;

    if (Trace_Write(sector, buf) < 0) {
        return -1;
    }
    return 0;
}

static int dir_find(const char *name) {
    DirEntry entry;
    for (int i = 0; i < MAX_FILES; i++) {
        if (dir_read_entry(i, &entry) < 0) {
            return -1;
        }
        /* An empty first byte marks a directory slot that is not in use. */
        if (entry.name[0] != '\0' && strcmp(entry.name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static int dir_find_free(void) {
    DirEntry entry;
    for (int i = 0; i < MAX_FILES; i++) {
        if (dir_read_entry(i, &entry) < 0) {
            return -1;
        }
        if (entry.name[0] == '\0') {
            return i;
        }
    }
    return -1;
}

static int is_file_open(int dir_idx) {
    for (int i = 0; i < MAX_OPEN; i++) {
        /* Deletion must not free clusters while a descriptor still uses this file. */
        if (open_files[i].in_use && open_files[i].dir_index == dir_idx) {
            return 1;
        }
    }
    return 0;
}

/* Allocate one usable cluster and mark it as the end of a new chain. */
static int allocate_cluster(void) {
    const int first_usable = 1; /* Cluster 0 is reserved because 0 means FAT_FREE. */
    const int usable_count = NUM_DATA_CLUSTERS - first_usable;
    int start = (alloc_policy == FIRST_FIT) ? first_usable : next_fit_cursor;

    if (start < first_usable || start >= NUM_DATA_CLUSTERS) {
        start = first_usable;
    }

    /* Visit every usable cluster once; modulo wraps next-fit back to cluster 1. */
    for (int i = 0; i < usable_count; i++) {
        int cluster = first_usable + ((start - first_usable + i) % usable_count);
        int32_t value;

        if (fat_get(cluster, &value) < 0) {
            return -1;
        }
        if (value == FAT_FREE) {
            /* Mark the cluster as a one-cluster chain before linking it to a file. */
            if (fat_set(cluster, FAT_EOF) < 0) {
                return -1;
            }
            next_fit_cursor = cluster + 1;
            if (next_fit_cursor >= NUM_DATA_CLUSTERS) {
                next_fit_cursor = first_usable;
            }
            return cluster;
        }
    }

    return -1;
}

/* Validate a chain and report its length and last cluster. */
static int chain_info(int first_cluster, int *count_out, int *last_out) {
    int count = 0;
    int last = FAT_EOF;
    int32_t current = first_cluster;

    while (current != FAT_EOF) {
        int32_t next;
        if (current <= 0 || current >= NUM_DATA_CLUSTERS ||
            count >= MAX_FILE_CLUSTERS || fat_get((int)current, &next) < 0) {
            return -1;
        }
        last = (int)current;
        count++;
        current = next;
    }

    if (count_out != NULL) {
        *count_out = count;
    }
    if (last_out != NULL) {
        *last_out = last;
    }
    return 0;
}

/* Find the cluster at a zero-based position in a file's FAT chain. */
static int chain_cluster_at(int first_cluster, int index, int *cluster_out) {
    int32_t current = first_cluster;

    if (index < 0 || index >= MAX_FILE_CLUSTERS) {
        return -1;
    }
    for (int i = 0; i < index; i++) {
        int32_t next;
        if (current <= 0 || current >= NUM_DATA_CLUSTERS ||
            fat_get((int)current, &next) < 0 || next == FAT_EOF) {
            return -1;
        }
        current = next;
    }
    if (current <= 0 || current >= NUM_DATA_CLUSTERS) {
        return -1;
    }
    *cluster_out = (int)current;
    return 0;
}

/* Refresh shared file metadata while keeping this descriptor's own file pointer. */
static int refresh_open_file(int fd, DirEntry *entry_out) {
    DirEntry entry;
    int dir_index = open_files[fd].dir_index;

    if (dir_read_entry(dir_index, &entry) < 0 || entry.name[0] == '\0') {
        return -1;
    }
    open_files[fd].first_cluster = entry.first_cluster;
    open_files[fd].size = entry.size;
    *entry_out = entry;
    return 0;
}

/* ---------- Directory & Open-File API ---------- */

int F_Create(char *name) {
    if (!is_mounted) {
        fsErrno = E_GENERAL;
        return -1;
    }
    if (!is_valid_name(name)) {
        fsErrno = E_NAME_INVALID;
        return -1;
    }
    if (dir_find(name) >= 0) {
        fsErrno = E_EXISTS;
        return -1;
    }
    int free_idx = dir_find_free();
    if (free_idx < 0) {
        fsErrno = E_DIR_FULL;
        return -1;
    }

    DirEntry entry;
    /* A zeroed name marks this slot as free; an empty file has no first cluster yet. */
    memset(&entry, 0, sizeof(DirEntry));
    strncpy(entry.name, name, MAX_FILENAME_LEN - 1);
    entry.first_cluster = FAT_EOF;
    entry.size = 0;

    if (dir_write_entry(free_idx, &entry) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }
    fsErrno = E_OK;
    return 0;
}

int F_Open(char *name) {
    if (!is_mounted) {
        fsErrno = E_GENERAL;
        return -1;
    }
    if (name == NULL) {
        fsErrno = E_NOT_FOUND;
        return -1;
    }
    int dir_idx = dir_find(name);
    if (dir_idx < 0) {
        fsErrno = E_NOT_FOUND;
        return -1;
    }

    int fd = -1;
    for (int i = 0; i < MAX_OPEN; i++) {
        if (!open_files[i].in_use) {
            fd = i;
            break;
        }
    }
    if (fd < 0) {
        fsErrno = E_TOO_MANY_OPEN;
        return -1;
    }

    DirEntry entry;
    if (dir_read_entry(dir_idx, &entry) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }

    open_files[fd].in_use = 1;
    open_files[fd].dir_index = dir_idx;
    open_files[fd].first_cluster = entry.first_cluster;
    open_files[fd].size = entry.size;
    /* A newly opened descriptor always starts reading or writing at byte zero. */
    open_files[fd].file_ptr = 0;

    fsErrno = E_OK;
    return fd;
}

int F_Close(int fd) {
    if (!is_mounted || fd < 0 || fd >= MAX_OPEN || !open_files[fd].in_use) {
        fsErrno = E_BAD_FD;
        return -1;
    }
    open_files[fd].in_use = 0;
    fsErrno = E_OK;
    return 0;
}

int F_Delete(char *name) {
    if (!is_mounted) {
        fsErrno = E_GENERAL;
        return -1;
    }
    if (name == NULL) {
        fsErrno = E_NOT_FOUND;
        return -1;
    }
    int dir_idx = dir_find(name);
    if (dir_idx < 0) {
        fsErrno = E_NOT_FOUND;
        return -1;
    }
    if (is_file_open(dir_idx)) {
        fsErrno = E_FILE_IN_USE;
        return -1;
    }

    DirEntry entry;
    if (dir_read_entry(dir_idx, &entry) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }

    /* Save the next link before marking the current cluster free. */
    int32_t curr = entry.first_cluster;
    while (curr != FAT_EOF && curr > 0) {
        int32_t next;
        if (fat_get(curr, &next) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        if (fat_set(curr, FAT_FREE) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        curr = next;
    }

    /* Clearing the name makes this directory entry available for another file. */
    memset(&entry, 0, sizeof(DirEntry));
    if (dir_write_entry(dir_idx, &entry) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }

    fsErrno = E_OK;
    return 0;
}

int F_List(char *buf, int size) {
    if (!is_mounted) {
        fsErrno = E_GENERAL;
        return -1;
    }
    if (buf == NULL || size < 0) {
        fsErrno = E_BUFFER_TOO_SMALL;
        return -1;
    }

    DirEntry active[MAX_FILES];
    int count = 0;
    for (int i = 0; i < MAX_FILES; i++) {
        DirEntry entry;
        if (dir_read_entry(i, &entry) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        if (entry.name[0] != '\0') {
            active[count++] = entry;
        }
    }

    /* F_List returns whole entries, so the caller's buffer must fit all of them. */
    int needed = count * (int)sizeof(DirEntry);
    if (size < needed) {
        fsErrno = E_BUFFER_TOO_SMALL;
        return -1;
    }

    if (needed > 0) {
        memcpy(buf, active, (size_t)needed);
    }
    fsErrno = E_OK;
    return count;
}

int F_Read(int fd, void *buf, int size) {
    if (!is_mounted || fd < 0 || fd >= MAX_OPEN || !open_files[fd].in_use) {
        fsErrno = E_BAD_FD;
        return -1;
    }
    if (size < 0 || (size > 0 && buf == NULL)) {
        fsErrno = E_GENERAL;
        return -1;
    }
    if (size == 0) {
        fsErrno = E_OK;
        return 0;
    }

    DirEntry entry;
    if (refresh_open_file(fd, &entry) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }

    OpenFileEntry *open_file = &open_files[fd];
    if (open_file->file_ptr >= entry.size) {
        fsErrno = E_OK;
        return 0;
    }

    int remaining = entry.size - open_file->file_ptr;
    /* Reads may be shorter than requested when they reach the end of the file. */
    int bytes_to_read = (size < remaining) ? size : remaining;
    int bytes_read = 0;
    char sector_buf[SECTOR_SIZE];

    while (bytes_read < bytes_to_read) {
        int position = open_file->file_ptr + bytes_read;
        /* The file offset selects both a cluster in the chain and a byte in its sector. */
        int cluster_index = position / SECTOR_SIZE;
        int sector_offset = position % SECTOR_SIZE;
        int chunk = SECTOR_SIZE - sector_offset;
        int cluster;

        if (chunk > bytes_to_read - bytes_read) {
            chunk = bytes_to_read - bytes_read;
        }
        if (chain_cluster_at(entry.first_cluster, cluster_index, &cluster) < 0 ||
            Trace_Read(cluster_to_sector(cluster), sector_buf) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        memcpy((char *)buf + bytes_read, sector_buf + sector_offset, (size_t)chunk);
        bytes_read += chunk;
    }

    open_file->file_ptr += bytes_read;
    fsErrno = E_OK;
    return bytes_read;
}

int F_Write(int fd, void *buf, int size) {
    if (!is_mounted || fd < 0 || fd >= MAX_OPEN || !open_files[fd].in_use) {
        fsErrno = E_BAD_FD;
        return -1;
    }
    if (size < 0 || (size > 0 && buf == NULL)) {
        fsErrno = E_GENERAL;
        return -1;
    }
    if (size == 0) {
        fsErrno = E_OK;
        return 0;
    }

    DirEntry entry;
    if (refresh_open_file(fd, &entry) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }

    OpenFileEntry *open_file = &open_files[fd];
    int64_t write_end = (int64_t)open_file->file_ptr + size;
    int64_t new_size = (write_end > entry.size) ? write_end : entry.size;
    /* Check the file limit before allocating clusters or changing file data. */
    if (new_size > MAX_FILE_SIZE) {
        fsErrno = E_FILE_TOO_BIG;
        return -1;
    }

    int required_clusters = (int)((new_size + SECTOR_SIZE - 1) / SECTOR_SIZE);
    int existing_clusters;
    int last_cluster;
    if (chain_info(entry.first_cluster, &existing_clusters, &last_cluster) < 0 ||
        existing_clusters != (entry.size + SECTOR_SIZE - 1) / SECTOR_SIZE) {
        fsErrno = E_GENERAL;
        return -1;
    }

    /* Check free space up front so a normal out-of-space error leaves the chain alone. */
    int clusters_needed = required_clusters - existing_clusters;
    int free_clusters = FS_FreeClusters();
    if (free_clusters < 0) {
        return -1; /* FS_FreeClusters has already set fsErrno. */
    }
    if (free_clusters < clusters_needed) {
        fsErrno = E_NO_SPACE;
        return -1;
    }

    int first_cluster = entry.first_cluster;
    for (int i = 0; i < clusters_needed; i++) {
        int new_cluster = allocate_cluster();
        if (new_cluster < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        if (existing_clusters == 0 && i == 0) {
            first_cluster = new_cluster;
        } else {
            /* Link the old tail to the new cluster; the new entry already ends in FAT_EOF. */
            if (last_cluster <= 0 || fat_set(last_cluster, new_cluster) < 0) {
                fsErrno = E_GENERAL;
                return -1;
            }
        }
        last_cluster = new_cluster;
        existing_clusters++;
    }

    int bytes_written = 0;
    char sector_buf[SECTOR_SIZE];
    while (bytes_written < size) {
        int position = open_file->file_ptr + bytes_written;
        int cluster_index = position / SECTOR_SIZE;
        int sector_offset = position % SECTOR_SIZE;
        int chunk = SECTOR_SIZE - sector_offset;
        int cluster;

        if (chunk > size - bytes_written) {
            chunk = size - bytes_written;
        }
        /* Read-modify-write preserves bytes outside this part of the sector. */
        if (chain_cluster_at(first_cluster, cluster_index, &cluster) < 0 ||
            Trace_Read(cluster_to_sector(cluster), sector_buf) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        memcpy(sector_buf + sector_offset, (const char *)buf + bytes_written, (size_t)chunk);
        if (Trace_Write(cluster_to_sector(cluster), sector_buf) < 0) {
            fsErrno = E_GENERAL;
            return -1;
        }
        bytes_written += chunk;
    }

    /* Save the new chain head and size only after the data sectors have been written. */
    entry.first_cluster = first_cluster;
    entry.size = (int32_t)new_size;
    if (dir_write_entry(open_file->dir_index, &entry) < 0) {
        fsErrno = E_GENERAL;
        return -1;
    }

    /* Keep all descriptors for this file aware of its updated shared metadata. */
    for (int i = 0; i < MAX_OPEN; i++) {
        if (open_files[i].in_use && open_files[i].dir_index == open_file->dir_index) {
            open_files[i].first_cluster = first_cluster;
            open_files[i].size = (int)new_size;
        }
    }
    open_file->file_ptr += bytes_written;
    fsErrno = E_OK;
    return bytes_written;
}
