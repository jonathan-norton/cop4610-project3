#include "commands.h"
#include "dir.h"
#include "openfile.h"

#include <string.h>

/*
 * Shared checks for commands that act on an already open file in the
 * current directory. Prints the error and returns -1 on failure,
 * otherwise returns the open file table index.
 */
static int lookup_open_file(fs_t *fs, const char *arg, int need_mode, const char *cmd)
{
    uint8_t name[11];
    dir_slot_t slot;
    int index;

    format_name(arg, name);
    if (dir_find(fs, fs->cwd_cluster, name, &slot) != 0) {
        printf("Error: '%s' does not exist\n", arg);
        return -1;
    }
    if (entry_is_directory(&slot.entry)) {
        printf("Error: '%s' is a directory\n", arg);
        return -1;
    }

    index = of_find(fs->cwd_cluster, name);
    if (index < 0) {
        printf("Error: '%s' is not open\n", arg);
        return -1;
    }
    if ((of_get(index)->mode & need_mode) != need_mode) {
        printf("Error: '%s' is not open for %s\n", arg, cmd);
        return -1;
    }
    return index;
}

/* Converts an open flag to access bits. Returns 0 for an invalid flag. */
static int flag_to_mode(const char *flag)
{
    if (strcmp(flag, "-r") == 0)
        return MODE_READ;
    if (strcmp(flag, "-w") == 0)
        return MODE_WRITE;
    if (strcmp(flag, "-rw") == 0 || strcmp(flag, "-wr") == 0)
        return MODE_READ | MODE_WRITE;
    return 0;
}

/* open FILENAME FLAGS: adds a file to the open file table at offset 0 */
void cmd_open(fs_t *fs, tokenlist *tokens)
{
    uint8_t name[11];
    dir_slot_t slot;
    open_file_t *file;
    int mode;
    int index;

    if (tokens->size != 3) {
        printf("Error: usage: open [FILENAME] [-r|-w|-rw|-wr]\n");
        return;
    }

    mode = flag_to_mode(tokens->items[2]);
    if (mode == 0) {
        printf("Error: invalid mode '%s' (use -r, -w, -rw or -wr)\n", tokens->items[2]);
        return;
    }

    format_name(tokens->items[1], name);
    if (dir_find(fs, fs->cwd_cluster, name, &slot) != 0) {
        printf("Error: '%s' does not exist\n", tokens->items[1]);
        return;
    }
    if (entry_is_directory(&slot.entry)) {
        printf("Error: '%s' is a directory\n", tokens->items[1]);
        return;
    }
    if (of_find(fs->cwd_cluster, name) >= 0) {
        printf("Error: '%s' is already open\n", tokens->items[1]);
        return;
    }

    index = of_free_slot();
    if (index < 0) {
        printf("Error: too many open files (limit %d)\n", MAX_OPEN_FILES);
        return;
    }

    file = of_get(index);
    memset(file, 0, sizeof(*file));
    file->in_use = 1;
    memcpy(file->raw_name, name, 11);
    entry_display_name(&slot.entry, file->name);
    strcpy(file->flag, tokens->items[2]);
    file->mode = mode;
    file->offset = 0;
    file->dir_cluster = fs->cwd_cluster;
    file->entry_offset = slot.offset;
    snprintf(file->path, sizeof(file->path), "/%s%s%s", fs->cwd_path,
             fs->cwd_path[0] != '\0' ? "/" : "", file->name);
}

/* close FILENAME: removes a file from the open file table */
void cmd_close(fs_t *fs, tokenlist *tokens)
{
    int index;

    if (tokens->size != 2) {
        printf("Error: usage: close [FILENAME]\n");
        return;
    }

    index = lookup_open_file(fs, tokens->items[1], 0, "close");
    if (index < 0)
        return;

    memset(of_get(index), 0, sizeof(open_file_t));
}

/* lsof: lists every open file */
void cmd_lsof(fs_t *fs, tokenlist *tokens)
{
    int i;
    int any = 0;

    (void)fs;
    if (tokens->size != 1) {
        printf("Error: lsof takes no arguments\n");
        return;
    }

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        open_file_t *file = of_get(i);

        if (!file->in_use)
            continue;
        if (!any)
            printf("%-6s %-12s %-5s %-10s %s\n", "INDEX", "NAME", "MODE", "OFFSET", "PATH");
        any = 1;
        printf("%-6d %-12s %-5s %-10u %s\n", i, file->name, file->flag,
               file->offset, file->path);
    }

    if (!any)
        printf("No files are currently open.\n");
}

/* lseek FILENAME OFFSET: sets the read/write position of an open file */
void cmd_lseek(fs_t *fs, tokenlist *tokens)
{
    dir_entry_t entry;
    uint32_t offset;
    int index;

    if (tokens->size != 3) {
        printf("Error: usage: lseek [FILENAME] [OFFSET]\n");
        return;
    }
    if (parse_uint(tokens->items[2], &offset) != 0) {
        printf("Error: '%s' is not a valid offset\n", tokens->items[2]);
        return;
    }

    index = lookup_open_file(fs, tokens->items[1], 0, "lseek");
    if (index < 0)
        return;

    if (of_load_entry(fs, of_get(index), &entry) != 0) {
        printf("Error: could not read entry for '%s'\n", tokens->items[1]);
        return;
    }
    if (offset > entry.DIR_FileSize) {
        printf("Error: offset %u is larger than the file size (%u bytes)\n",
               offset, entry.DIR_FileSize);
        return;
    }

    of_get(index)->offset = offset;
}

/* read FILENAME SIZE: prints SIZE bytes from the file's offset */
void cmd_read(fs_t *fs, tokenlist *tokens)
{
    open_file_t *file;
    dir_entry_t entry;
    uint32_t size;
    uint32_t remaining;
    uint32_t pos;
    uint32_t cluster;
    int index;

    if (tokens->size != 3) {
        printf("Error: usage: read [FILENAME] [SIZE]\n");
        return;
    }
    if (parse_uint(tokens->items[2], &size) != 0) {
        printf("Error: '%s' is not a valid size\n", tokens->items[2]);
        return;
    }

    index = lookup_open_file(fs, tokens->items[1], MODE_READ, "reading");
    if (index < 0)
        return;
    file = of_get(index);

    if (of_load_entry(fs, file, &entry) != 0) {
        printf("Error: could not read entry for '%s'\n", tokens->items[1]);
        return;
    }

    /* Stop at end of file rather than reading past it */
    if (file->offset >= entry.DIR_FileSize)
        remaining = 0;
    else if (size > entry.DIR_FileSize - file->offset)
        remaining = entry.DIR_FileSize - file->offset;
    else
        remaining = size;

    /* Jump straight to the cluster holding the offset, then read across clusters */
    pos = file->offset;
    cluster = chain_cluster_at(fs, entry_first_cluster(&entry), pos / fs->bytes_per_cluster);

    while (remaining > 0 && !is_end_of_chain(cluster)) {
        uint8_t buf[512];
        uint32_t in_cluster = pos % fs->bytes_per_cluster;
        uint32_t chunk = fs->bytes_per_cluster - in_cluster;

        if (chunk > remaining)
            chunk = remaining;
        if (chunk > sizeof(buf))
            chunk = sizeof(buf);

        fseek(fs->img, cluster_to_offset(fs, cluster) + in_cluster, SEEK_SET);
        if (fread(buf, 1, chunk, fs->img) != chunk)
            break;
        fwrite(buf, 1, chunk, stdout);

        pos += chunk;
        remaining -= chunk;
        if (pos % fs->bytes_per_cluster == 0)
            cluster = fat_get(fs, cluster);
    }
    printf("\n");

    file->offset = pos;
}
