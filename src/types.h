#ifndef TYPES_H
#define TYPES_H

#define POINTER_SIZE_BYTES 4L

typedef enum {
    MECH_CONTIGUOUS = 1,
    MECH_LINKED     = 2,
    MECH_INDEXED    = 3
} AllocationMechanism;

typedef struct {
    long disk_size_mb;
    long block_size_kb;
    AllocationMechanism mechanism;
    long min_file_kb;
    long max_file_kb;
} SimConfig;

typedef struct {
    int id;
    long size_bytes;
    long data_blocks_count;
    long index_blocks_count;
    int start_block;
    int *data_blocks;
    int *index_blocks;
    int active;
} SimFile;

typedef struct {
    int found;
    long offset_bytes;
    long logical_block;
    int physical_block;
    int disk_accesses;
} AccessResult;

typedef struct {
    long total_blocks;
    long free_blocks;
    long used_blocks;
    long largest_free_run;
    long external_frag_blocks;
    double external_frag_pct;
    long free_fragments_count;
} DiskMetrics;

typedef struct {
    long files_created;
    long files_deleted;
    long total_access_ops;
    long total_disk_accesses;
    double ext_frag_pct_sum;
    long ext_frag_samples;
    double max_ext_frag_pct;
} SimStats;

#endif /* TYPES_H */
