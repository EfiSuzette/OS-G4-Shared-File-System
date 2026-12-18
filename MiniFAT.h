// OS Assignment: A Shared File System
// Group: 4
// Members: Liya Haziqah Binti Mohamad Hafiz (1002371688), Efi Suzette Dicken (1301852270),
//          Cheryl Waston (1002268149), Raghd Mohammed Mahyoub (1002268809)
// Date: 03/12/2026
// File purpose: Header file for the MiniFAT file system implementation, 
//               defining constants, data structures, and function prototypes 
//               for mounting, unmounting, creating, opening, closing, deleting, 
//               listing, reading, and writing files.

#ifndef MINIFAT_H
#define MINIFAT_H

#include <stdint.h>
#include "LibDisk/LibDisk.h"

/* Disk layout constants (derived from SECTOR_SIZE=512, NUM_SECTORS=10000) */
#define SUPERBLOCK_SECTOR   0
#define FAT_START_SECTOR    1
#define FAT_NUM_SECTORS     78
#define ROOT_DIR_START      79
#define ROOT_DIR_SECTORS    4
#define DATA_START_SECTOR   83
#define NUM_DATA_CLUSTERS   9917

#define ENTRIES_PER_FAT_SECTOR  (SECTOR_SIZE / (int)sizeof(int32_t)) /* 128 */
#define DIR_ENTRIES_PER_SECTOR  (SECTOR_SIZE / (int)sizeof(DirEntry)) /* 16 */

/* Superblock & FAT markers */
#define MINIFAT_MAGIC       0x4D464154  /* "MFAT" */
#define FAT_FREE            0
#define FAT_EOF             -1

/* File system limits */
#define MAX_FILENAME_LEN    24          /* 23 chars + '\0' */
#define MAX_FILES           64          /* 4 directory sectors * 16 entries */
#define MAX_FILE_CLUSTERS   64
#define MAX_FILE_SIZE       (MAX_FILE_CLUSTERS * SECTOR_SIZE) /* 32768 bytes */
#define MAX_OPEN            16

/* Allocation policies */
#define FIRST_FIT           0
#define NEXT_FIT            1

/* Error codes */
typedef enum {
    E_OK = 0,
    E_GENERAL,
    E_EXISTS,
    E_NAME_INVALID,
    E_DIR_FULL,
    E_NOT_FOUND,
    E_TOO_MANY_OPEN,
    E_BAD_FD,
    E_NO_SPACE,
    E_FILE_TOO_BIG,
    E_FILE_IN_USE,
    E_BUFFER_TOO_SMALL
} FsError_t;

extern int fsErrno;

/* On-disk Superblock (stored in sector 0) */
typedef struct {
    int32_t magic;
    int32_t total_clusters;
} Superblock;

/* On-disk Directory Entry (exactly 32 bytes) */
typedef struct {
    char    name[MAX_FILENAME_LEN];
    int32_t first_cluster;
    int32_t size;
} DirEntry;

/* In-memory Open-File Table entry */
typedef struct {
    int in_use;
    int dir_index;
    int first_cluster;
    int size;
    int file_ptr;
} OpenFileEntry;

/* Trace wrappers around LibDisk (logs accessed sectors to trace.txt) */
int Trace_Read(int sector, char *buf);
int Trace_Write(int sector, char *buf);

/* MiniFAT API */
int FS_Mount(char *diskfile, int policy);
int FS_Unmount(void);
int F_Create(char *name);
int F_Open(char *name);
int F_Read(int fd, void *buf, int size);
int F_Write(int fd, void *buf, int size);
int F_Close(int fd);
int F_Delete(char *name);
int F_List(char *buf, int size);
int FS_FreeClusters(void);

#endif /* MINIFAT_H */
