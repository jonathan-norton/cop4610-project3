#include "commands.h"
#include "dir.h"
#include "openfile.h"

#include <string.h>

/*
 * Frees an entry's data, then marks the entry deleted. Data goes first so
 * a failure part way never leaves clusters that nothing points to.
 */
static void delete_entry(fs_t *fs, dir_slot_t *slot)
{
    uint32_t first = entry_first_cluster(&slot->entry);

    if (first >= 2)
        fat_free_chain(fs, first);

    slot->entry.DIR_Name[0] = DIR_ENTRY_FREE;
    dir_write_entry(fs, slot->offset, &slot->entry);
}

/* rm FILENAME: deletes a closed file and reclaims its clusters */
void cmd_rm(fs_t *fs, tokenlist *tokens)
{
    uint8_t name[11];
    dir_slot_t slot;

    if (tokens->size != 2) {
        printf("Error: usage: rm [FILENAME]\n");
        return;
    }

    format_name(tokens->items[1], name);
    if (dir_find(fs, fs->cwd_cluster, name, &slot) != 0) {
        printf("Error: '%s' does not exist\n", tokens->items[1]);
        return;
    }
    if (entry_is_directory(&slot.entry)) {
        printf("Error: '%s' is a directory (use rmdir)\n", tokens->items[1]);
        return;
    }
    if (of_find(fs->cwd_cluster, name) >= 0) {
        printf("Error: '%s' is open; close it first\n", tokens->items[1]);
        return;
    }

    delete_entry(fs, &slot);
}

/* rmdir visitor: stops at the first entry that is not "." or ".." */
static int find_real_entry(const fs_t *fs, const dir_slot_t *slot, void *ctx)
{
    (void)fs;
    (void)ctx;
    if (slot->entry.DIR_Name[0] == '.'
        && (slot->entry.DIR_Name[1] == ' ' || slot->entry.DIR_Name[1] == '.'))
        return 0;
    return 1;
}

/* rmdir DIRNAME: deletes an empty directory and reclaims its clusters */
void cmd_rmdir(fs_t *fs, tokenlist *tokens)
{
    uint8_t name[11];
    dir_slot_t slot;
    uint32_t dir_cluster;

    if (tokens->size != 2) {
        printf("Error: usage: rmdir [DIRNAME]\n");
        return;
    }
    if (strcmp(tokens->items[1], ".") == 0 || strcmp(tokens->items[1], "..") == 0) {
        printf("Error: cannot remove '%s'\n", tokens->items[1]);
        return;
    }

    format_name(tokens->items[1], name);
    if (dir_find(fs, fs->cwd_cluster, name, &slot) != 0) {
        printf("Error: '%s' does not exist\n", tokens->items[1]);
        return;
    }
    if (!entry_is_directory(&slot.entry)) {
        printf("Error: '%s' is not a directory\n", tokens->items[1]);
        return;
    }

    dir_cluster = resolve_dir_cluster(fs, entry_first_cluster(&slot.entry));
    if (of_any_open_in_dir(dir_cluster)) {
        printf("Error: a file in '%s' is open; close it first\n", tokens->items[1]);
        return;
    }
    if (dir_iterate(fs, dir_cluster, find_real_entry, NULL) != 0) {
        printf("Error: '%s' is not empty\n", tokens->items[1]);
        return;
    }

    delete_entry(fs, &slot);
}
