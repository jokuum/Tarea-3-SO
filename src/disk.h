#ifndef DISK_H
#define DISK_H

#include "types.h"

typedef struct {
    long total_blocks;
    long free_blocks;
    long block_size_bytes;
    AllocationMechanism mechanism;
    int *owner_id;    /* -1 = libre */
    int *next_block;  /* -1 = sin siguiente */
} Disk;

Disk *disk_create(const SimConfig *cfg);
void disk_destroy(Disk *disk);

long disk_usable_bytes_per_block(const Disk *disk);
long disk_pointers_per_index_block(const Disk *disk);
void disk_calc_required_blocks(const Disk *disk, long file_size_bytes,
                                 long *out_data_blocks, long *out_index_blocks);

typedef enum {
    ALLOC_OK = 0,
    ALLOC_ERR_NO_SPACE = 1,
    ALLOC_ERR_EXT_FRAG = 2,
    ALLOC_ERR_INTERNAL = 3
} AllocStatus;

DiskMetrics disk_get_metrics(const Disk *disk);
void disk_print_metrics(const Disk *disk);

AllocStatus disk_allocate_file(Disk *disk, int file_id, long file_size_bytes, SimFile *out_file);
void disk_free_file(Disk *disk, SimFile *file);
AccessResult disk_access_logical_pos(const Disk *disk, const SimFile *file, long offset_bytes);
void disk_print_file_blocks(const Disk *disk, const SimFile *file);

#endif /* DISK_H */
