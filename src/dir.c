/*
 * dir.c - reading and changing directories.
 *
 * A directory is stored like a file: a cluster chain whose bytes are an
 * array of 32-byte entries. The first byte of an entry's name says what the
 * slot holds: 0x00 means this slot and every later one are unused, 0xE5
 * means the entry was deleted, and anything else is a live entry.
 */
#include "dir.h"

#include <ctype.h>
#include <string.h>

/*
 * Every command that looks inside a directory (ls, cd, open, rm, ...) goes
 * through this one walker and passes a small visitor callback, so the
 * rules for skipping deleted and long-name entries live in one place.
 */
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

            /* 0x00: nothing after this slot was ever used, stop now */
            if (slot.entry.DIR_Name[0] == DIR_ENTRY_END)
                return 0;
            /* 0xE5: deleted entry, later slots may still be live */
            if (slot.entry.DIR_Name[0] == DIR_ENTRY_FREE)
                continue;
            /* Long-name pieces set all four low attribute bits; we skip them */
            if ((slot.entry.DIR_Attr & ATTR_LONG_NAME) == ATTR_LONG_NAME)
                continue;
            /* The volume label lives in root but is not a file */
            if (slot.entry.DIR_Attr & ATTR_VOLUME_ID)
                continue;

            if (visit(fs, &slot, ctx) != 0)
                return 1;
        }

        /* This cluster is done; follow the FAT to the directory's next one */
        cluster = fat_get(fs, cluster);
    }

    return 0;
}

/* Context for dir_find: the name we want and where to put the match */
typedef struct {
    const uint8_t *name;
    dir_slot_t *out;
} find_ctx_t;

/* dir_find visitor: compares all 11 stored name bytes, stops on a match */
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

/*
 * Rewrites one 32-byte entry in place. Commands remember an entry's offset
 * from dir_find, so renaming, resizing or deleting is a single write.
 * fflush pushes the change to the image right away.
 */
int dir_write_entry(fs_t *fs, long offset, const dir_entry_t *entry)
{
    fseek(fs->img, offset, SEEK_SET);
    if (fwrite(entry, sizeof(dir_entry_t), 1, fs->img) != 1)
        return -1;
    fflush(fs->img);
    return 0;
}

int dir_add_entry(fs_t *fs, uint32_t dir_cluster, const dir_entry_t *entry,
                  long *out_offset)
{
    uint32_t cluster = resolve_dir_cluster(fs, dir_cluster);
    uint32_t entries_per_cluster = fs->bytes_per_cluster / sizeof(dir_entry_t);
    uint32_t clusters_seen = 0;
    uint32_t last = cluster;    /* last cluster of the chain, for growing it */
    uint32_t added;
    long offset;

    /*
     * Reuse the first deleted (0xE5) or never-used (0x00) slot. Filling a
     * 0x00 slot is safe because every slot after it is also 0x00, which
     * still marks the end of the directory.
     */
    while (!is_end_of_chain(cluster) && cluster >= 2
           && clusters_seen++ <= fs->data_clusters) {
        long base = cluster_to_offset(fs, cluster);
        uint32_t i;

        for (i = 0; i < entries_per_cluster; i++) {
            uint8_t first = 0;

            offset = base + (long)i * sizeof(dir_entry_t);
            fseek(fs->img, offset, SEEK_SET);
            if (fread(&first, 1, 1, fs->img) != 1)
                return -1;

            if (first == DIR_ENTRY_FREE || first == DIR_ENTRY_END) {
                if (out_offset != NULL)
                    *out_offset = offset;
                return dir_write_entry(fs, offset, entry);
            }
        }

        last = cluster;
        cluster = fat_get(fs, cluster);
    }

    /*
     * Directory is full: grow it by one zeroed cluster, link it after the
     * old last cluster, and put the entry in the new cluster's first slot.
     */
    added = fat_alloc_cluster(fs);
    if (added == 0)
        return -1;
    if (fat_set(fs, last, added) != 0)
        return -1;

    offset = cluster_to_offset(fs, added);
    if (out_offset != NULL)
        *out_offset = offset;
    return dir_write_entry(fs, offset, entry);
}

/*
 * New names must fit the 8-byte name field (we never use the extension)
 * and use only characters the FAT spec allows in short names.
 */
int valid_new_name(const char *name)
{
    /* Characters the FAT spec forbids in a short name, plus space */
    const char *bad = "\"*+,./:;<=>?[\\]| ";
    size_t len = strlen(name);
    size_t i;

    if (len == 0 || len > 8)
        return 0;

    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];

        /* Reject control characters and anything outside printable ASCII */
        if (c < 0x20 || c > 0x7E || strchr(bad, c) != NULL)
            return 0;
    }
    return 1;
}

/*
 * Stored names are 11 bytes, uppercase and padded with spaces, so a lookup
 * converts what the user typed into that form and compares bytes directly.
 */
void format_name(const char *input, uint8_t out[11])
{
    size_t i;

    memset(out, ' ', 11);

    /* "." and ".." are stored literally, not split into name and extension */
    if (strcmp(input, ".") == 0 || strcmp(input, "..") == 0) {
        memcpy(out, input, strlen(input));
        return;
    }

    /* Names have no extension, so characters fill the bytes left to right */
    for (i = 0; i < 11 && input[i] != '\0'; i++)
        out[i] = (uint8_t)toupper((unsigned char)input[i]);
}

/*
 * The reverse of format_name for printing: drops the space padding and
 * shows an extension as ".EXT" only if the image's entry has one.
 */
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

/*
 * The FAT spec says a ".." entry whose parent is root stores cluster 0,
 * but root really lives at BPB_RootClus, so callers pass clusters here.
 */
uint32_t resolve_dir_cluster(const fs_t *fs, uint32_t cluster)
{
    return cluster == 0 ? fs->bpb.BPB_RootClus : cluster;
}

/* True when the entry's directory attribute bit (0x10) is set */
int entry_is_directory(const dir_entry_t *entry)
{
    return (entry->DIR_Attr & ATTR_DIRECTORY) != 0;
}
