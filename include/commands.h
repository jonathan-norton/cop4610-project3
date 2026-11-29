#pragma once

#include "fat32.h"
#include "lexer.h"

/* Part 1: Mounting */
void cmd_info(fs_t *fs, tokenlist *tokens);
