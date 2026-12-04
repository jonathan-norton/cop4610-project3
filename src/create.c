#include "commands.h"
#include "dir.h"

#include <string.h>

/*
 * Checks the argument count, the name, and that nothing in the current
 * directory already uses it. Fills name on success. Returns 0 if OK.
 */
static int check_new_name(fs_t *fs, tokenlist *tokens, const char *cmd, uint8_t name[11])
{
    dir_slot_t existing;

    if (tokens->size != 2) {
        printf("Error: usage: %s [NAME]\n", cmd);
        return -1;
    }
    if (!valid_new_name(tokens->items[1])) {
        printf("Error: '%s' is not a valid name (1 to 8 characters, no extension)\n",
               tokens->items[1]);
        return -1;
    }

    format_name(tokens->items[1], name);
    if (dir_find(fs, fs->cwd_cluster, name, &existing) == 0) {
        printf("Error: '%s' already exists\n", tokens->items[1]);
        return -1;
    }
    return 0;
}

/* Builds a short-name entry with every field we do not use set to 0 */
static void init_entry(dir_entry_t *entry, const uint8_t name[11], uint8_t attr,
                       uint32_t cluster)
{
    memset(entry, 0, sizeof(*entry));
    memcpy(entry->DIR_Name, name, 11);
    entry->DIR_Attr = attr;
    entry_set_first_cluster(entry, cluster);
}

/* creat FILENAME: adds an empty file. No cluster until something is written. */
void cmd_creat(fs_t *fs, tokenlist *tokens)
{
    uint8_t name[11];
    dir_entry_t entry;

    if (check_new_name(fs, tokens, "creat", name) != 0)
        return;

    init_entry(&entry, name, ATTR_ARCHIVE, 0);
    if (dir_add_entry(fs, fs->cwd_cluster, &entry, NULL) != 0)
        printf("Error: could not create '%s' (image may be full)\n", tokens->items[1]);
}

/* mkdir DIRNAME: adds a directory with its own cluster holding "." and ".." */
void cmd_mkdir(fs_t *fs, tokenlist *tokens)
{
    uint8_t name[11];
    uint8_t dot[11];
    uint8_t dotdot[11];
    dir_entry_t entry;
    uint32_t cluster;
    uint32_t parent;
    long base;

    if (check_new_name(fs, tokens, "mkdir", name) != 0)
        return;

    cluster = fat_alloc_cluster(fs);
    if (cluster == 0) {
        printf("Error: could not create '%s' (image is full)\n", tokens->items[1]);
        return;
    }

    /* ".." stores 0 when the parent is root, matching the existing image */
    parent = (fs->cwd_cluster == fs->bpb.BPB_RootClus) ? 0 : fs->cwd_cluster;
    format_name(".", dot);
    format_name("..", dotdot);
    base = cluster_to_offset(fs, cluster);

    /* Fill in the new directory before linking it, so a failure leaves no half-made entry */
    init_entry(&entry, dot, ATTR_DIRECTORY, cluster);
    dir_write_entry(fs, base, &entry);
    init_entry(&entry, dotdot, ATTR_DIRECTORY, parent);
    dir_write_entry(fs, base + (long)sizeof(dir_entry_t), &entry);

    init_entry(&entry, name, ATTR_DIRECTORY, cluster);
    if (dir_add_entry(fs, fs->cwd_cluster, &entry, NULL) != 0) {
        fat_set(fs, cluster, FAT_FREE);
        printf("Error: could not create '%s' (image may be full)\n", tokens->items[1]);
    }
}
