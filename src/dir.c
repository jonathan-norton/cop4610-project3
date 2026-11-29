#include "dir.h"

#include <ctype.h>
#include <string.h>

int dir_iterate(const fs_t *fs, uint32_t dir_cluster, dir_visit_fn visit, void *ctx)
{
    uint32_t cluster = resolve_dir_cluster(fs, dir_cluster);
    uint32_t entries_per_cluster = fs->bytes_per_cluster / sizeof(dir_entry_t);
    uint32_t clusters_seen = 0;

    /* clusters_seen guards against a corrupt FAT that loops forever */
    while (!is_end_of_chain(cluster) && cluster >= 2
           && clusters_seen++ <= fs->data_clusters) {
        long base = cluster_to_offset(fs, cluster);
        uint32_t i;

        for (i = 0; i < entries_per_cluster; i++) {
            dir_slot_t slot;

            slot.offset = base + (long)i * sizeof(dir_entry_t);
            fseek(fs->img, slot.offset, SEEK_SET);
            if (fread(&slot.entry, sizeof(dir_entry_t), 1, fs->img) != 1)
                return 0;

            if (slot.entry.DIR_Name[0] == DIR_ENTRY_END)
                return 0;
            if (slot.entry.DIR_Name[0] == DIR_ENTRY_FREE)
                continue;
            if ((slot.entry.DIR_Attr & ATTR_LONG_NAME) == ATTR_LONG_NAME)
                continue;
            if (slot.entry.DIR_Attr & ATTR_VOLUME_ID)
                continue;

            if (visit(fs, &slot, ctx) != 0)
                return 1;
        }

        cluster = fat_get(fs, cluster);
    }

    return 0;
}

/* Context for dir_find: the name we want and where to put the match */
typedef struct {
    const uint8_t *name;
    dir_slot_t *out;
} find_ctx_t;

static int match_name(const fs_t *fs, const dir_slot_t *slot, void *ctx)
{
    find_ctx_t *find = ctx;

    (void)fs;
    if (memcmp(slot->entry.DIR_Name, find->name, 11) != 0)
        return 0;

    *find->out = *slot;
    return 1;
}

int dir_find(const fs_t *fs, uint32_t dir_cluster, const uint8_t name[11],
             dir_slot_t *out)
{
    find_ctx_t find = { name, out };

    return dir_iterate(fs, dir_cluster, match_name, &find) == 1 ? 0 : -1;
}

void format_name(const char *input, uint8_t out[11])
{
    size_t i;

    memset(out, ' ', 11);

    /* "." and ".." are stored literally, not split into name and extension */
    if (strcmp(input, ".") == 0 || strcmp(input, "..") == 0) {
        memcpy(out, input, strlen(input));
        return;
    }

    for (i = 0; i < 11 && input[i] != '\0'; i++)
        out[i] = (uint8_t)toupper((unsigned char)input[i]);
}

void entry_display_name(const dir_entry_t *entry, char out[DISPLAY_NAME_LEN])
{
    int len = 0;
    int i;

    for (i = 0; i < 8 && entry->DIR_Name[i] != ' '; i++)
        out[len++] = (char)entry->DIR_Name[i];

    /* Only add a dot when the 3-byte extension is not blank */
    if (entry->DIR_Name[8] != ' ') {
        out[len++] = '.';
        for (i = 8; i < 11 && entry->DIR_Name[i] != ' '; i++)
            out[len++] = (char)entry->DIR_Name[i];
    }

    out[len] = '\0';
}

uint32_t resolve_dir_cluster(const fs_t *fs, uint32_t cluster)
{
    return cluster == 0 ? fs->bpb.BPB_RootClus : cluster;
}

int entry_is_directory(const dir_entry_t *entry)
{
    return (entry->DIR_Attr & ATTR_DIRECTORY) != 0;
}
