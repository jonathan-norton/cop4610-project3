#include "fat32.h"

#include <string.h>

/*
 * Opens the image, reads the boot sector, and precomputes the region
 * boundaries every other command depends on. Returns 0 on success.
 */
int fs_mount(fs_t *fs, const char *path)
{
    const char *base;

    memset(fs, 0, sizeof(*fs));

    fs->img = fopen(path, "r+");
    if (fs->img == NULL) {
        fprintf(stderr, "Error: could not open image '%s'\n", path);
        return -1;
    }

    if (fread(&fs->bpb, sizeof(bpb_t), 1, fs->img) != 1) {
        fprintf(stderr, "Error: could not read boot sector of '%s'\n", path);
        fclose(fs->img);
        fs->img = NULL;
        return -1;
    }

    if (fs->bpb.BPB_BytsPerSec == 0 || fs->bpb.BPB_SecPerClus == 0
        || fs->bpb.BPB_FATSz32 == 0) {
        fprintf(stderr, "Error: '%s' is not a FAT32 image\n", path);
        fclose(fs->img);
        fs->img = NULL;
        return -1;
    }

    /* Prompt shows only the file name, not the directories leading to it */
    base = strrchr(path, '/');
    base = (base != NULL) ? base + 1 : path;
    strncpy(fs->img_name, base, MAX_PATH_LEN - 1);

    fs->first_fat_sector = fs->bpb.BPB_RsvdSecCnt;
    fs->first_data_sector = fs->bpb.BPB_RsvdSecCnt
                            + fs->bpb.BPB_NumFATs * fs->bpb.BPB_FATSz32;
    fs->bytes_per_cluster = (uint32_t)fs->bpb.BPB_BytsPerSec
                            * fs->bpb.BPB_SecPerClus;
    fs->data_clusters = (fs->bpb.BPB_TotSec32 - fs->first_data_sector)
                        / fs->bpb.BPB_SecPerClus;
    fs->fat_entries = fs->bpb.BPB_FATSz32 * fs->bpb.BPB_BytsPerSec / 4;

    fs->cwd_cluster = fs->bpb.BPB_RootClus;
    fs->cwd_path[0] = '\0';

    return 0;
}

/* Flushes pending writes and closes the image */
void fs_unmount(fs_t *fs)
{
    if (fs->img != NULL) {
        fclose(fs->img);
        fs->img = NULL;
    }
}

/*
 * Byte offset in the image where a data cluster starts.
 * Clusters 0 and 1 are reserved, so cluster 2 is the first data cluster.
 */
long cluster_to_offset(const fs_t *fs, uint32_t cluster)
{
    long sector = (long)(cluster - 2) * fs->bpb.BPB_SecPerClus + fs->first_data_sector;

    return sector * fs->bpb.BPB_BytsPerSec;
}

/* Byte offset of a cluster's entry in the given FAT copy (0 or 1) */
static long fat_entry_offset(const fs_t *fs, uint32_t cluster, int fat_index)
{
    long fat_start = (long)(fs->first_fat_sector + fat_index * fs->bpb.BPB_FATSz32)
                     * fs->bpb.BPB_BytsPerSec;

    return fat_start + (long)cluster * 4;
}

/* Reads the FAT entry for a cluster: the next cluster in its chain */
uint32_t fat_get(const fs_t *fs, uint32_t cluster)
{
    uint32_t value = 0;

    fseek(fs->img, fat_entry_offset(fs, cluster, 0), SEEK_SET);
    if (fread(&value, sizeof(value), 1, fs->img) != 1)
        return FAT_EOC;

    return value & FAT_ENTRY_MASK;
}

/*
 * Writes a FAT entry in every FAT copy so the copies never disagree.
 * The top 4 bits of an entry are reserved and are preserved.
 */
int fat_set(fs_t *fs, uint32_t cluster, uint32_t value)
{
    int i;

    for (i = 0; i < fs->bpb.BPB_NumFATs; i++) {
        uint32_t old = 0;
        long offset = fat_entry_offset(fs, cluster, i);

        fseek(fs->img, offset, SEEK_SET);
        if (fread(&old, sizeof(old), 1, fs->img) != 1)
            return -1;

        value = (old & ~FAT_ENTRY_MASK) | (value & FAT_ENTRY_MASK);

        fseek(fs->img, offset, SEEK_SET);
        if (fwrite(&value, sizeof(value), 1, fs->img) != 1)
            return -1;
    }

    fflush(fs->img);
    return 0;
}

/* True when a FAT value marks the end of a cluster chain */
int is_end_of_chain(uint32_t value)
{
    return (value & FAT_ENTRY_MASK) >= FAT_EOC_MIN;
}

uint32_t fat_alloc_cluster(fs_t *fs)
{
    uint8_t zeros[512] = { 0 };
    uint32_t last = fs->data_clusters + 1;  /* highest valid cluster number */
    uint32_t cluster;

    for (cluster = 2; cluster <= last; cluster++) {
        uint32_t written = 0;

        if (fat_get(fs, cluster) != FAT_FREE)
            continue;
        if (fat_set(fs, cluster, FAT_EOC) != 0)
            return 0;

        /* Stale bytes from an old file would look like directory entries */
        fseek(fs->img, cluster_to_offset(fs, cluster), SEEK_SET);
        while (written < fs->bytes_per_cluster) {
            uint32_t chunk = fs->bytes_per_cluster - written;

            if (chunk > sizeof(zeros))
                chunk = sizeof(zeros);
            fwrite(zeros, 1, chunk, fs->img);
            written += chunk;
        }
        fflush(fs->img);
        return cluster;
    }
    return 0;
}

uint32_t fat_free_chain(fs_t *fs, uint32_t first_cluster)
{
    uint32_t cluster = first_cluster;
    uint32_t freed = 0;

    /* Save the next link before clearing the current one, or the chain is lost */
    while (cluster >= 2 && !is_end_of_chain(cluster) && freed <= fs->data_clusters) {
        uint32_t next = fat_get(fs, cluster);

        if (next == FAT_FREE)
            break;      /* already free: chain is damaged, stop rather than wander */
        fat_set(fs, cluster, FAT_FREE);
        freed++;
        cluster = next;
    }
    return freed;
}

uint32_t chain_cluster_at(const fs_t *fs, uint32_t first_cluster, uint32_t index)
{
    uint32_t cluster = first_cluster;

    if (cluster < 2)
        return FAT_EOC;

    while (index > 0) {
        cluster = fat_get(fs, cluster);
        if (is_end_of_chain(cluster) || cluster < 2)
            return FAT_EOC;
        index--;
    }
    return cluster;
}

/* A directory entry splits its first cluster into high and low halves */
uint32_t entry_first_cluster(const dir_entry_t *entry)
{
    return ((uint32_t)entry->DIR_FstClusHI << 16) | entry->DIR_FstClusLO;
}

void entry_set_first_cluster(dir_entry_t *entry, uint32_t cluster)
{
    entry->DIR_FstClusHI = (uint16_t)(cluster >> 16);
    entry->DIR_FstClusLO = (uint16_t)(cluster & 0xFFFF);
}
