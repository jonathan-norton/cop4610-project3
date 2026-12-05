/*
 * fat32.c - low-level access to the FAT32 image.
 *
 * A FAT32 image is laid out as consecutive regions of sectors:
 *
 *   [ reserved (boot sector) ][ FAT #1 ][ FAT #2 ][ data region (clusters) ]
 *
 * The FAT is an array of 4-byte entries, one per cluster. Entry N holds the
 * number of the cluster that follows cluster N in its file, so a file is a
 * linked list ("chain") of clusters that ends with an end-of-chain marker.
 * Everything in this file either converts between cluster numbers and byte
 * offsets or reads and updates that linked list.
 */
#include "fat32.h"

#include <string.h>

/*
 * Opens the image, reads the boot sector, and precomputes the region
 * boundaries every other command depends on. Returns 0 on success.
 * The image is opened "r+" (read and write, never truncate) so commands
 * can update it in place without losing existing data.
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

    /* These fields are divisors below; zero means the file is not FAT32 */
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

    /* FAT #1 starts right after the reserved sectors */
    fs->first_fat_sector = fs->bpb.BPB_RsvdSecCnt;

    /* The data region starts after the reserved sectors and every FAT copy */
    fs->first_data_sector = fs->bpb.BPB_RsvdSecCnt
                            + fs->bpb.BPB_NumFATs * fs->bpb.BPB_FATSz32;
    fs->bytes_per_cluster = (uint32_t)fs->bpb.BPB_BytsPerSec
                            * fs->bpb.BPB_SecPerClus;

    /* Sectors left after the FATs, grouped into clusters (shown by info) */
    fs->data_clusters = (fs->bpb.BPB_TotSec32 - fs->first_data_sector)
                        / fs->bpb.BPB_SecPerClus;

    /* FAT size in bytes divided by 4 bytes per entry (shown by info) */
    fs->fat_entries = fs->bpb.BPB_FATSz32 * fs->bpb.BPB_BytsPerSec / 4;

    /* The shell starts in the root directory, whose cluster the BPB gives */
    fs->cwd_cluster = fs->bpb.BPB_RootClus;
    fs->cwd_path[0] = '\0';

    return 0;
}

/* Closes the image; fclose also flushes any writes still buffered */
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

/*
 * Byte offset of a cluster's entry in the given FAT copy (0 or 1).
 * The FAT copies sit back to back, each BPB_FATSz32 sectors long, and
 * every entry is 4 bytes, so cluster N's entry is at FAT start + N * 4.
 */
static long fat_entry_offset(const fs_t *fs, uint32_t cluster, int fat_index)
{
    long fat_start = (long)(fs->first_fat_sector + fat_index * fs->bpb.BPB_FATSz32)
                     * fs->bpb.BPB_BytsPerSec;

    return fat_start + (long)cluster * 4;
}

/*
 * Reads the FAT entry for a cluster: the next cluster in its chain.
 * Only FAT #1 is read, because fat_set keeps every copy identical.
 * A failed read returns end-of-chain so callers stop walking instead of
 * following a garbage cluster number.
 */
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

        /* Keep the old reserved high bits, replace the low 28 bits */
        value = (old & ~FAT_ENTRY_MASK) | (value & FAT_ENTRY_MASK);

        fseek(fs->img, offset, SEEK_SET);
        if (fwrite(&value, sizeof(value), 1, fs->img) != 1)
            return -1;
    }

    fflush(fs->img);
    return 0;
}

/* True when a FAT value marks the end of a cluster chain (0x0FFFFFF8 and up) */
int is_end_of_chain(uint32_t value)
{
    return (value & FAT_ENTRY_MASK) >= FAT_EOC_MIN;
}

/*
 * First-fit allocation: scans the FAT from cluster 2 and takes the first
 * free entry. The cluster is marked end-of-chain before anything else so
 * it can never be handed out twice; the caller links it into a chain.
 */
uint32_t fat_alloc_cluster(fs_t *fs)
{
    uint8_t zeros[512] = { 0 };
    /* Numbering starts at 2, so the last cluster is data_clusters + 1 */
    uint32_t last = fs->data_clusters + 1;
    uint32_t cluster;

    for (cluster = 2; cluster <= last; cluster++) {
        uint32_t written = 0;

        if (fat_get(fs, cluster) != FAT_FREE)
            continue;
        if (fat_set(fs, cluster, FAT_EOC) != 0)
            return 0;

        /*
         * Zero the cluster. Stale bytes from a deleted file would otherwise
         * look like directory entries, and zeros mean "end of directory".
         * It is written in 512-byte chunks to avoid a cluster-sized buffer.
         */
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

/*
 * Used by rm and rmdir to give a file's clusters back. Only the FAT is
 * changed; the data bytes stay on disk until the cluster is reused.
 */
uint32_t fat_free_chain(fs_t *fs, uint32_t first_cluster)
{
    uint32_t cluster = first_cluster;
    uint32_t freed = 0;

    /*
     * Save the next link before clearing the current one, or the chain is
     * lost. Counting freed clusters stops a corrupt, looping chain.
     */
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

/*
 * read and write use this to jump to the cluster holding a byte offset:
 * index = offset / bytes_per_cluster, then follow that many FAT links.
 */
uint32_t chain_cluster_at(const fs_t *fs, uint32_t first_cluster, uint32_t index)
{
    uint32_t cluster = first_cluster;

    /* Cluster 0 means the file is empty and owns no clusters yet */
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

/*
 * A directory entry stores its 32-bit first cluster as two 16-bit halves
 * (a FAT12/16 holdover), so these helpers join and split them.
 */
uint32_t entry_first_cluster(const dir_entry_t *entry)
{
    return ((uint32_t)entry->DIR_FstClusHI << 16) | entry->DIR_FstClusLO;
}

void entry_set_first_cluster(dir_entry_t *entry, uint32_t cluster)
{
    entry->DIR_FstClusHI = (uint16_t)(cluster >> 16);
    entry->DIR_FstClusLO = (uint16_t)(cluster & 0xFFFF);
}
