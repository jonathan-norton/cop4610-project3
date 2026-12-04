#include "commands.h"
#include "dir.h"
#include "openfile.h"

#include <string.h>

/*
 * Finds the text between the first and last double quote of the raw
 * input line. Works on the raw line because the lexer splits on spaces,
 * which would lose runs of spaces inside the string. Returns 0 on success.
 */
static int extract_quoted(const char *line, const char **start, size_t *len)
{
    const char *first = strchr(line, '"');
    const char *last = strrchr(line, '"');

    if (first == NULL || last == first)
        return -1;

    *start = first + 1;
    *len = (size_t)(last - first - 1);
    return 0;
}

/*
 * Returns the cluster after `cluster` in a file's chain, allocating and
 * linking a new one when the chain ends. Returns 0 if the image is full.
 */
static uint32_t next_or_alloc(fs_t *fs, uint32_t cluster)
{
    uint32_t next = fat_get(fs, cluster);
    uint32_t added;

    if (!is_end_of_chain(next) && next >= 2)
        return next;

    added = fat_alloc_cluster(fs);
    if (added == 0)
        return 0;
    if (fat_set(fs, cluster, added) != 0)
        return 0;
    return added;
}

/* write FILENAME "STRING": writes at the file's offset, growing it if needed */
void cmd_write(fs_t *fs, tokenlist *tokens)
{
    open_file_t *file;
    dir_entry_t entry;
    const char *data;
    size_t len;
    uint32_t pos;
    uint32_t cluster;
    uint32_t hops;
    size_t done = 0;
    int index;

    if (tokens->size < 3 || tokens->items[2][0] != '"'
        || extract_quoted(fs->raw_line, &data, &len) != 0) {
        printf("Error: usage: write [FILENAME] \"[STRING]\"\n");
        return;
    }

    index = of_lookup_open(fs, tokens->items[1], MODE_WRITE, "writing");
    if (index < 0)
        return;
    file = of_get(index);

    if (of_load_entry(fs, file, &entry) != 0) {
        printf("Error: could not read entry for '%s'\n", tokens->items[1]);
        return;
    }
    if (len == 0)
        return;

    /* An empty file from creat has no cluster yet */
    cluster = entry_first_cluster(&entry);
    if (cluster < 2) {
        cluster = fat_alloc_cluster(fs);
        if (cluster == 0) {
            printf("Error: image is full\n");
            return;
        }
        entry_set_first_cluster(&entry, cluster);
    }

    /* Walk (and grow, if needed) to the cluster that holds the offset */
    pos = file->offset;
    for (hops = pos / fs->bytes_per_cluster; hops > 0 && cluster != 0; hops--)
        cluster = next_or_alloc(fs, cluster);

    while (done < len && cluster != 0) {
        uint32_t in_cluster = pos % fs->bytes_per_cluster;
        size_t chunk = fs->bytes_per_cluster - in_cluster;

        if (chunk > len - done)
            chunk = len - done;

        fseek(fs->img, cluster_to_offset(fs, cluster) + in_cluster, SEEK_SET);
        if (fwrite(data + done, 1, chunk, fs->img) != chunk)
            break;

        done += chunk;
        pos += (uint32_t)chunk;
        if (done < len && pos % fs->bytes_per_cluster == 0)
            cluster = next_or_alloc(fs, cluster);
    }

    if (done < len)
        printf("Error: image is full, wrote %lu of %lu bytes\n",
               (unsigned long)done, (unsigned long)len);

    /* Size only grows: overwriting the middle of a file keeps its length */
    if (pos > entry.DIR_FileSize)
        entry.DIR_FileSize = pos;
    dir_write_entry(fs, file->entry_offset, &entry);

    file->offset = pos;
}

/* Rewrites a moved directory's ".." so it points at its new parent */
static void update_dotdot(fs_t *fs, const dir_entry_t *moved, uint32_t new_parent)
{
    uint8_t dotdot[11];
    dir_slot_t slot;

    format_name("..", dotdot);
    if (dir_find(fs, entry_first_cluster(moved), dotdot, &slot) != 0)
        return;

    /* Root is stored as 0, matching how the image already records it */
    if (new_parent == fs->bpb.BPB_RootClus)
        new_parent = 0;
    entry_set_first_cluster(&slot.entry, new_parent);
    dir_write_entry(fs, slot.offset, &slot.entry);
}

/* mv SOURCE DEST: renames SOURCE, or moves it into the directory DEST */
void cmd_mv(fs_t *fs, tokenlist *tokens)
{
    uint8_t src_name[11];
    uint8_t dest_name[11];
    dir_slot_t src;
    dir_slot_t dest;
    dir_slot_t clash;
    uint32_t dest_cluster;
    const char *src_arg;
    const char *dest_arg;

    if (tokens->size != 3) {
        printf("Error: usage: mv [FILENAME/DIRNAME] [NEW_NAME/DIRNAME]\n");
        return;
    }
    src_arg = tokens->items[1];
    dest_arg = tokens->items[2];

    if (strcmp(src_arg, ".") == 0 || strcmp(src_arg, "..") == 0) {
        printf("Error: cannot move '%s'\n", src_arg);
        return;
    }

    format_name(src_arg, src_name);
    if (dir_find(fs, fs->cwd_cluster, src_name, &src) != 0) {
        printf("Error: '%s' does not exist\n", src_arg);
        return;
    }
    if (!entry_is_directory(&src.entry) && of_find(fs->cwd_cluster, src_name) >= 0) {
        printf("Error: '%s' is open; close it first\n", src_arg);
        return;
    }

    /* Root has no "." or ".." entries, so these never reach the lookup there */
    if (strcmp(dest_arg, ".") == 0)
        return;
    if (strcmp(dest_arg, "..") == 0 && fs->cwd_path[0] == '\0') {
        printf("Error: the root directory has no parent\n");
        return;
    }

    format_name(dest_arg, dest_name);

    /* DEST does not exist: this is a rename in place */
    if (dir_find(fs, fs->cwd_cluster, dest_name, &dest) != 0) {
        if (!valid_new_name(dest_arg)) {
            printf("Error: '%s' is not a valid name (1 to 8 characters, no extension)\n",
                   dest_arg);
            return;
        }
        memcpy(src.entry.DIR_Name, dest_name, 11);
        dir_write_entry(fs, src.offset, &src.entry);
        return;
    }

    /* DEST exists: it must be a directory to move into */
    if (!entry_is_directory(&dest.entry)) {
        printf("Error: '%s' is a file, not a directory\n", dest_arg);
        return;
    }
    if (dest.offset == src.offset) {
        printf("Error: cannot move '%s' into itself\n", src_arg);
        return;
    }

    dest_cluster = resolve_dir_cluster(fs, entry_first_cluster(&dest.entry));
    if (dest_cluster == resolve_dir_cluster(fs, fs->cwd_cluster))
        return;     /* "mv X ." leaves X where it is */

    if (dir_find(fs, dest_cluster, src_name, &clash) == 0) {
        printf("Error: '%s' already exists in '%s'\n", src_arg, dest_arg);
        return;
    }

    /* Add the new entry before removing the old one, so nothing is ever lost */
    if (dir_add_entry(fs, dest_cluster, &src.entry, NULL) != 0) {
        printf("Error: could not move '%s' (image may be full)\n", src_arg);
        return;
    }
    if (entry_is_directory(&src.entry))
        update_dotdot(fs, &src.entry, dest_cluster);

    src.entry.DIR_Name[0] = DIR_ENTRY_FREE;
    dir_write_entry(fs, src.offset, &src.entry);
}
