#pragma once

#include "fat32.h"
#include "lexer.h"

/* Part 1: Mounting */
void cmd_info(fs_t *fs, tokenlist *tokens);

/* Part 2: Navigation */
void cmd_cd(fs_t *fs, tokenlist *tokens);
void cmd_ls(fs_t *fs, tokenlist *tokens);
