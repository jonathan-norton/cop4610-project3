#pragma once

#include "fat32.h"
#include "lexer.h"

/* Part 1: Mounting */
void cmd_info(fs_t *fs, tokenlist *tokens);

/* Part 2: Navigation */
void cmd_cd(fs_t *fs, tokenlist *tokens);
void cmd_ls(fs_t *fs, tokenlist *tokens);

/* Part 3: Create */
void cmd_mkdir(fs_t *fs, tokenlist *tokens);
void cmd_creat(fs_t *fs, tokenlist *tokens);

/* Part 4: Read */
void cmd_open(fs_t *fs, tokenlist *tokens);
void cmd_close(fs_t *fs, tokenlist *tokens);
void cmd_lsof(fs_t *fs, tokenlist *tokens);
void cmd_lseek(fs_t *fs, tokenlist *tokens);
void cmd_read(fs_t *fs, tokenlist *tokens);

/* Part 5: Update */
void cmd_write(fs_t *fs, tokenlist *tokens);
void cmd_mv(fs_t *fs, tokenlist *tokens);

/* Part 6: Delete */
void cmd_rm(fs_t *fs, tokenlist *tokens);
void cmd_rmdir(fs_t *fs, tokenlist *tokens);
