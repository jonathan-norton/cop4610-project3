#include "commands.h"
#include "dir.h"

#include <string.h>

/* ls helper: prints one entry's name */
static int print_entry(const fs_t *fs, const dir_slot_t *slot, void *ctx)
{
    char name[DISPLAY_NAME_LEN];

    (void)fs;
    (void)ctx;
    entry_display_name(&slot->entry, name);
    printf("%s\n", name);
    return 0;
}

/* ls: lists every entry in the current working directory */
void cmd_ls(fs_t *fs, tokenlist *tokens)
{
    if (tokens->size != 1) {
        printf("Error: ls takes no arguments\n");
        return;
    }

    dir_iterate(fs, fs->cwd_cluster, print_entry, NULL);
}

/* Removes the last component of the prompt path: "BLUE/BLUE1" -> "BLUE" */
static void path_pop(char *path)
{
    char *slash = strrchr(path, '/');

    if (slash != NULL)
        *slash = '\0';
    else
        path[0] = '\0';
}

/* Adds a component to the prompt path: "BLUE" -> "BLUE/BLUE1" */
static int path_push(char *path, const char *name)
{
    size_t needed = strlen(path) + strlen(name) + 2;

    if (needed > MAX_PATH_LEN)
        return -1;

    if (path[0] != '\0')
        strcat(path, "/");
    strcat(path, name);
    return 0;
}

/* cd DIRNAME: moves the current working directory one level */
void cmd_cd(fs_t *fs, tokenlist *tokens)
{
    uint8_t name[11];
    dir_slot_t slot;
    char display[DISPLAY_NAME_LEN];

    if (tokens->size != 2) {
        printf("Error: usage: cd [DIRNAME]\n");
        return;
    }

    /* Root has no ".." entry, so handle it before the lookup */
    if (strcmp(tokens->items[1], "..") == 0 && fs->cwd_path[0] == '\0') {
        printf("Error: already at the root directory\n");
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

    entry_display_name(&slot.entry, display);
    if (strcmp(display, ".") == 0)
        return;

    if (strcmp(display, "..") == 0) {
        path_pop(fs->cwd_path);
    } else if (path_push(fs->cwd_path, display) != 0) {
        printf("Error: path too long\n");
        return;
    }

    fs->cwd_cluster = resolve_dir_cluster(fs, entry_first_cluster(&slot.entry));
}
