#include "openfile.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* The open file table. Closing a file clears its slot; slots never shift. */
static open_file_t open_files[MAX_OPEN_FILES];

int of_find(uint32_t dir_cluster, const uint8_t raw_name[11])
{
    int i;

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (open_files[i].in_use && open_files[i].dir_cluster == dir_cluster
            && memcmp(open_files[i].raw_name, raw_name, 11) == 0)
            return i;
    }
    return -1;
}

open_file_t *of_get(int index)
{
    return &open_files[index];
}

int of_free_slot(void)
{
    int i;

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (!open_files[i].in_use)
            return i;
    }
    return -1;
}

int of_any_open_in_dir(uint32_t dir_cluster)
{
    int i;

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (open_files[i].in_use && open_files[i].dir_cluster == dir_cluster)
            return 1;
    }
    return 0;
}

int of_load_entry(const fs_t *fs, const open_file_t *file, dir_entry_t *entry)
{
    fseek(fs->img, file->entry_offset, SEEK_SET);
    return fread(entry, sizeof(dir_entry_t), 1, fs->img) == 1 ? 0 : -1;
}

int parse_uint(const char *text, uint32_t *out)
{
    char *end;
    unsigned long value;

    if (text[0] < '0' || text[0] > '9')
        return -1;

    errno = 0;
    value = strtoul(text, &end, 10);
    if (errno != 0 || *end != '\0' || value > 0xFFFFFFFFUL)
        return -1;

    *out = (uint32_t)value;
    return 0;
}
