#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "commands.h"
#include "fat32.h"
#include "lexer.h"

/* Prints [NAME_OF_IMAGE]/[PATH_IN_IMAGE]/> */
static void print_prompt(const fs_t *fs)
{
    if (fs->cwd_path[0] == '\0')
        printf("%s/>", fs->img_name);
    else
        printf("%s/%s/>", fs->img_name, fs->cwd_path);
    fflush(stdout);
}

/* Maps a command name to the function that implements it */
typedef struct {
    const char *name;
    void (*run)(fs_t *fs, tokenlist *tokens);
} command_entry;

static const command_entry COMMANDS[] = {
    { "info", cmd_info },
    { "cd",   cmd_cd },
    { "ls",   cmd_ls },
    { "mkdir", cmd_mkdir },
    { "creat", cmd_creat },
    { "open", cmd_open },
    { "close", cmd_close },
    { "lsof", cmd_lsof },
    { "lseek", cmd_lseek },
    { "read", cmd_read },
    { "write", cmd_write },
    { "mv",   cmd_mv },
    { "rm",   cmd_rm },
    { "rmdir", cmd_rmdir },
};

#define NUM_COMMANDS (sizeof(COMMANDS) / sizeof(COMMANDS[0]))

/* Runs one parsed line. Returns 1 when the user asked to exit. */
static int dispatch(fs_t *fs, tokenlist *tokens)
{
    size_t i;

    if (strcmp(tokens->items[0], "exit") == 0) {
        if (tokens->size != 1) {
            printf("Error: exit takes no arguments\n");
            return 0;
        }
        return 1;
    }

    for (i = 0; i < NUM_COMMANDS; i++) {
        if (strcmp(tokens->items[0], COMMANDS[i].name) == 0) {
            COMMANDS[i].run(fs, tokens);
            return 0;
        }
    }

    printf("Error: unknown command '%s'\n", tokens->items[0]);
    return 0;
}

int main(int argc, char *argv[])
{
    fs_t fs;
    int done = 0;

    if (argc != 2) {
        fprintf(stderr, "Usage: %s [FAT32 IMAGE]\n", argv[0]);
        return EXIT_FAILURE;
    }

    if (fs_mount(&fs, argv[1]) != 0)
        return EXIT_FAILURE;

    while (!done) {
        char *input;
        tokenlist *tokens;

        print_prompt(&fs);
        input = get_input();

        /* Ctrl-D: leave the same way exit does */
        if (feof(stdin) && input[0] == '\0') {
            free(input);
            printf("\n");
            break;
        }

        tokens = get_tokens(input);
        fs.raw_line = input;
        if (tokens->size > 0)
            done = dispatch(&fs, tokens);

        free(input);
        free_tokens(tokens);
    }

    fs_unmount(&fs);
    return EXIT_SUCCESS;
}
