#pragma once

#include "fat32.h"

/* Length of a display name: 8 + '.' + 3 + '\0' */
#define DISPLAY_NAME_LEN 13

/* A directory entry plus the byte offset where it lives in the image */
typedef struct {
    dir_entry_t entry;
    long offset;    /* lets later commands rewrite or delete this entry */
} dir_slot_t;

/*
 * Called once for each live short-name entry in a directory.
 * Return 0 to keep going, nonzero to stop early.
 */
typedef int (*dir_visit_fn)(const fs_t *fs, const dir_slot_t *slot, void *ctx);

/*
 * Walks every live short-name entry in the directory starting at
 * dir_cluster, following its cluster chain. Long-name, deleted and
 * volume-label entries are skipped. Returns 1 if the visitor stopped
 * early, 0 if every entry was visited.
 */
int dir_iterate(const fs_t *fs, uint32_t dir_cluster, dir_visit_fn visit, void *ctx);

/* Looks up an 11-byte name in a directory. Returns 0 if found. */
int dir_find(const fs_t *fs, uint32_t dir_cluster, const uint8_t name[11],
             dir_slot_t *out);

/*
 * Writes a new entry into the first free slot of a directory. When every
 * cluster is full, allocates one more and chains it onto the directory.
 * Stores where the entry landed in out_offset (may be NULL). Returns 0 on success.
 */
int dir_add_entry(fs_t *fs, uint32_t dir_cluster, const dir_entry_t *entry,
                  long *out_offset);

/* Overwrites the entry stored at offset. Returns 0 on success. */
int dir_write_entry(fs_t *fs, long offset, const dir_entry_t *entry);

/* True when name is a legal new file or directory name (1 to 8 chars) */
int valid_new_name(const char *name);

/* Turns user input like "red" into the stored form "RED        " */
void format_name(const char *input, uint8_t out[11]);

/* Turns a stored name like "RED        " back into "RED" for printing */
void entry_display_name(const dir_entry_t *entry, char out[DISPLAY_NAME_LEN]);

/* ".." entries that point at root store cluster 0; map that to the root cluster */
uint32_t resolve_dir_cluster(const fs_t *fs, uint32_t cluster);

int entry_is_directory(const dir_entry_t *entry);
