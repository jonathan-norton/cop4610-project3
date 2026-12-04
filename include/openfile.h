#pragma once

#include "fat32.h"
#include "dir.h"

#define MAX_OPEN_FILES  10

/* Access bits for an open file */
#define MODE_READ       0x1
#define MODE_WRITE      0x2

/* One slot in the open file table, modeled on a file descriptor */
typedef struct {
    int in_use;
    uint8_t raw_name[11];           /* name as stored on the image */
    char name[DISPLAY_NAME_LEN];    /* name as typed and printed */
    char flag[4];                   /* "-r", "-w", "-rw" or "-wr" */
    int mode;                       /* MODE_READ and/or MODE_WRITE */
    uint32_t offset;                /* current read/write position in bytes */
    uint32_t dir_cluster;           /* directory the file lives in */
    long entry_offset;              /* where its directory entry sits in the image */
    char path[MAX_PATH_LEN + DISPLAY_NAME_LEN + 2]; /* absolute path, shown by lsof */
} open_file_t;

/* Index of the open file with this name in dir_cluster, or -1 */
int of_find(uint32_t dir_cluster, const uint8_t raw_name[11]);

/* Slot at an index (0 to MAX_OPEN_FILES - 1) */
open_file_t *of_get(int index);

/* Lowest free slot, or -1 when all 10 are in use */
int of_free_slot(void);

/* True when any open file lives in dir_cluster (rmdir uses this) */
int of_any_open_in_dir(uint32_t dir_cluster);

/* Re-reads the file's directory entry so size and first cluster are current */
int of_load_entry(const fs_t *fs, const open_file_t *file, dir_entry_t *entry);

/*
 * Shared checks for commands that act on an already open file in the
 * current directory: it exists, is not a directory, is open, and was
 * opened with need_mode. Prints the error and returns -1 on failure,
 * otherwise returns the open file table index.
 */
int of_lookup_open(const fs_t *fs, const char *arg, int need_mode, const char *verb);

/* Parses a non-negative decimal number. Returns 0 on success. */
int parse_uint(const char *text, uint32_t *out);
