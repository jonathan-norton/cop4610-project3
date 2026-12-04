#pragma once

#include <stdio.h>
#include <stdint.h>

/* Directory entry attribute bits (FAT spec section 6) */
#define ATTR_READ_ONLY  0x01
#define ATTR_HIDDEN     0x02
#define ATTR_SYSTEM     0x04
#define ATTR_VOLUME_ID  0x08
#define ATTR_DIRECTORY  0x10
#define ATTR_ARCHIVE    0x20
#define ATTR_LONG_NAME  (ATTR_READ_ONLY | ATTR_HIDDEN | ATTR_SYSTEM | ATTR_VOLUME_ID)

/* Markers stored in DIR_Name[0] */
#define DIR_ENTRY_FREE  0xE5    /* entry was deleted, keep scanning */
#define DIR_ENTRY_END   0x00    /* no entries after this one */

/* FAT entry values. Only the low 28 bits of an entry are meaningful. */
#define FAT_ENTRY_MASK  0x0FFFFFFF
#define FAT_FREE        0x00000000
#define FAT_EOC_MIN     0x0FFFFFF8  /* any value >= this ends a chain */
#define FAT_EOC         0x0FFFFFFF  /* value we write to end a chain */

#define MAX_PATH_LEN    512

/*
 * Boot sector / BIOS Parameter Block, the first 90 bytes of the image.
 * packed removes compiler padding so each field sits at its spec offset,
 * and an x86 CPU reads the multi-byte fields in little endian for us.
 */
typedef struct __attribute__((packed)) {
    uint8_t  BS_jmpBoot[3];     /* offset 0  */
    uint8_t  BS_OEMName[8];     /* offset 3  */
    uint16_t BPB_BytsPerSec;    /* offset 11 */
    uint8_t  BPB_SecPerClus;    /* offset 13 */
    uint16_t BPB_RsvdSecCnt;    /* offset 14 */
    uint8_t  BPB_NumFATs;       /* offset 16 */
    uint16_t BPB_RootEntCnt;    /* offset 17, always 0 on FAT32 */
    uint16_t BPB_TotSec16;      /* offset 19, always 0 on FAT32 */
    uint8_t  BPB_Media;         /* offset 21 */
    uint16_t BPB_FATSz16;       /* offset 22, always 0 on FAT32 */
    uint16_t BPB_SecPerTrk;     /* offset 24 */
    uint16_t BPB_NumHeads;      /* offset 26 */
    uint32_t BPB_HiddSec;       /* offset 28 */
    uint32_t BPB_TotSec32;      /* offset 32 */
    uint32_t BPB_FATSz32;       /* offset 36 */
    uint16_t BPB_ExtFlags;      /* offset 40 */
    uint16_t BPB_FSVer;         /* offset 42 */
    uint32_t BPB_RootClus;      /* offset 44 */
    uint16_t BPB_FSInfo;        /* offset 48 */
    uint16_t BPB_BkBootSec;     /* offset 50 */
    uint8_t  BPB_Reserved[12];  /* offset 52 */
    uint8_t  BS_DrvNum;         /* offset 64 */
    uint8_t  BS_Reserved1;      /* offset 65 */
    uint8_t  BS_BootSig;        /* offset 66 */
    uint32_t BS_VolID;          /* offset 67 */
    uint8_t  BS_VolLab[11];     /* offset 71 */
    uint8_t  BS_FilSysType[8];  /* offset 82 */
} bpb_t;

/* Short-name directory entry, 32 bytes (FAT spec section 6) */
typedef struct __attribute__((packed)) {
    uint8_t  DIR_Name[11];      /* 8 name + 3 extension, space padded */
    uint8_t  DIR_Attr;
    uint8_t  DIR_NTRes;
    uint8_t  DIR_CrtTimeTenth;
    uint16_t DIR_CrtTime;
    uint16_t DIR_CrtDate;
    uint16_t DIR_LstAccDate;
    uint16_t DIR_FstClusHI;
    uint16_t DIR_WrtTime;
    uint16_t DIR_WrtDate;
    uint16_t DIR_FstClusLO;
    uint32_t DIR_FileSize;
} dir_entry_t;

/* Everything the shell needs to know about the mounted image */
typedef struct {
    FILE *img;                      /* image opened in "r+" mode */
    char img_name[MAX_PATH_LEN];    /* shown in the prompt */
    bpb_t bpb;

    /* Values derived once from the BPB at mount time */
    uint32_t first_fat_sector;      /* start of FAT #1 */
    uint32_t first_data_sector;     /* start of the data region */
    uint32_t bytes_per_cluster;
    uint32_t data_clusters;         /* clusters in the data region */
    uint32_t fat_entries;           /* 4-byte entries in one FAT */

    /* Current working directory */
    uint32_t cwd_cluster;
    char cwd_path[MAX_PATH_LEN];    /* "" at root, "RED" or "BLUE/BLUE1" below */

    /* The full line typed by the user; write needs its exact spacing */
    const char *raw_line;
} fs_t;

/* Mounting (fat32.c) */
int fs_mount(fs_t *fs, const char *path);
void fs_unmount(fs_t *fs);

/* Region math (fat32.c) */
long cluster_to_offset(const fs_t *fs, uint32_t cluster);

/* FAT access (fat32.c) */
uint32_t fat_get(const fs_t *fs, uint32_t cluster);
int fat_set(fs_t *fs, uint32_t cluster, uint32_t value);
int is_end_of_chain(uint32_t value);

/*
 * Finds the first free cluster, marks it end-of-chain in every FAT and
 * zero-fills its data. Returns the cluster number, or 0 if the disk is full.
 */
uint32_t fat_alloc_cluster(fs_t *fs);

/* Marks every cluster in a chain free, in every FAT. Returns clusters freed. */
uint32_t fat_free_chain(fs_t *fs, uint32_t first_cluster);

/* The index-th cluster of a chain (0 = first), or FAT_EOC if it is shorter */
uint32_t chain_cluster_at(const fs_t *fs, uint32_t first_cluster, uint32_t index);

/* Directory entry fields (fat32.c) */
uint32_t entry_first_cluster(const dir_entry_t *entry);
void entry_set_first_cluster(dir_entry_t *entry, uint32_t cluster);
