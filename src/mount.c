#include "commands.h"

/* info: prints the boot sector values the spec asks for, one per line */
void cmd_info(fs_t *fs, tokenlist *tokens)
{
    long image_size;

    if (tokens->size != 1) {
        printf("Error: info takes no arguments\n");
        return;
    }

    fseek(fs->img, 0, SEEK_END);
    image_size = ftell(fs->img);

    printf("position of root cluster: %u\n", fs->bpb.BPB_RootClus);
    printf("bytes per sector: %u\n", fs->bpb.BPB_BytsPerSec);
    printf("sectors per cluster: %u\n", fs->bpb.BPB_SecPerClus);
    printf("total # of clusters in data region: %u\n", fs->data_clusters);
    printf("# of entries in one FAT: %u\n", fs->fat_entries);
    printf("size of image (in bytes): %ld\n", image_size);
}
