#include <stdio.h>
#include <stdlib.h>
#include "disk.h"

Disk *disk_create(const SimConfig *cfg) {
    if (!cfg) {
        return NULL;
    }

    Disk *disk = (Disk *)malloc(sizeof(Disk));
    if (!disk) {
        return NULL;
    }

    disk->total_blocks = (cfg->disk_size_mb * 1024L) / cfg->block_size_kb;
    disk->free_blocks = disk->total_blocks;
    disk->block_size_bytes = cfg->block_size_kb * 1024L;
    disk->mechanism = cfg->mechanism;

    disk->owner_id = (int *)malloc((size_t)disk->total_blocks * sizeof(int));
    disk->next_block = (int *)malloc((size_t)disk->total_blocks * sizeof(int));
    if (!disk->owner_id || !disk->next_block) {
        free(disk->owner_id);
        free(disk->next_block);
        free(disk);
        return NULL;
    }

    for (long i = 0; i < disk->total_blocks; i++) {
        disk->owner_id[i] = -1;
        disk->next_block[i] = -1;
    }

    return disk;
}

void disk_destroy(Disk *disk) {
    if (!disk) {
        return;
    }
    free(disk->owner_id);
    free(disk->next_block);
    free(disk);
}

long disk_usable_bytes_per_block(const Disk *disk) {
    if (!disk) {
        return 0;
    }
    if (disk->mechanism == MECH_LINKED) {
        // Se descuenta el puntero al siguiente bloque
        return disk->block_size_bytes - POINTER_SIZE_BYTES;
    }
    return disk->block_size_bytes;
}

long disk_pointers_per_index_block(const Disk *disk) {
    if (!disk) {
        return 0;
    }
    return disk->block_size_bytes / POINTER_SIZE_BYTES;
}

void disk_calc_required_blocks(const Disk *disk, long file_size_bytes,
                                 long *out_data_blocks, long *out_index_blocks) {
    if (!disk || !out_data_blocks || !out_index_blocks) {
        return;
    }

    long usable = disk_usable_bytes_per_block(disk);
    long data_blocks = (file_size_bytes + usable - 1) / usable;
    if (data_blocks < 1) {
        data_blocks = 1;
    }

    long index_blocks = 0;
    if (disk->mechanism == MECH_INDEXED) {
        long ptrs_per_block = disk_pointers_per_index_block(disk);
        if (data_blocks <= ptrs_per_block) {
            index_blocks = 1;
        } else {
            // Si no alcanza un bloque indice, los intermedios reservan 1 puntero para enlazar al siguiente
            long remaining = data_blocks;
            while (remaining > ptrs_per_block) {
                index_blocks++;
                remaining -= (ptrs_per_block - 1);
            }
            index_blocks++;
        }
    }

    *out_data_blocks = data_blocks;
    *out_index_blocks = index_blocks;
}

DiskMetrics disk_get_metrics(const Disk *disk) {
    DiskMetrics m = {0};
    if (!disk) {
        return m;
    }

    m.total_blocks = disk->total_blocks;
    m.free_blocks = disk->free_blocks;
    m.used_blocks = disk->total_blocks - disk->free_blocks;

    long current_run = 0;
    long largest_run = 0;
    long fragments = 0;

    for (long i = 0; i < disk->total_blocks; i++) {
        if (disk->owner_id[i] == -1) {
            if (current_run == 0) {
                fragments++;
            }
            current_run++;
            if (current_run > largest_run) {
                largest_run = current_run;
            }
        } else {
            current_run = 0;
        }
    }

    m.largest_free_run = largest_run;
    m.free_fragments_count = fragments;

    if (disk->mechanism == MECH_CONTIGUOUS && m.free_blocks > 0) {
        m.external_frag_blocks = m.free_blocks - m.largest_free_run;
        m.external_frag_pct = ((double)m.external_frag_blocks / (double)m.free_blocks) * 100.0;
    } else {
        m.external_frag_blocks = 0;
        m.external_frag_pct = 0.0;
    }

    return m;
}

void disk_print_metrics(const Disk *disk) {
    DiskMetrics m = disk_get_metrics(disk);
    double used_pct = (m.total_blocks > 0)
                          ? ((double)m.used_blocks / (double)m.total_blocks) * 100.0
                          : 0.0;

    printf("  [Disco] Ocupados: %ld/%ld bloques (%.2f%%) | Libres: %ld | Huecos: %ld | Mayor hueco contiguo: %ld | Frag. externa: %ld bloques (%.2f%%)\n",
           m.used_blocks, m.total_blocks, used_pct, m.free_blocks,
           m.free_fragments_count, m.largest_free_run,
           m.external_frag_blocks, m.external_frag_pct);
}

static long find_contiguous_run(const Disk *disk, long needed) {
    long run = 0;
    long start = 0;

    for (long i = 0; i < disk->total_blocks; i++) {
        if (disk->owner_id[i] == -1) {
            if (run == 0) {
                start = i;
            }
            run++;
            if (run == needed) {
                return start;
            }
        } else {
            run = 0;
        }
    }
    return -1;
}

static long pick_free_blocks(Disk *disk, int file_id, long count, int *out_blocks, int link_chain) {
    long picked = 0;
    for (long i = 0; i < disk->total_blocks && picked < count; i++) {
        if (disk->owner_id[i] == -1) {
            disk->owner_id[i] = file_id;
            disk->next_block[i] = -1;
            out_blocks[picked] = (int)i;
            if (link_chain && picked > 0) {
                disk->next_block[out_blocks[picked - 1]] = (int)i;
            }
            picked++;
        }
    }
    return picked;
}

AllocStatus disk_allocate_file(Disk *disk, int file_id, long file_size_bytes, SimFile *out_file) {
    if (!disk || !out_file || file_size_bytes <= 0) {
        return ALLOC_ERR_INTERNAL;
    }

    long data_blocks = 0;
    long index_blocks = 0;
    disk_calc_required_blocks(disk, file_size_bytes, &data_blocks, &index_blocks);

    long total_needed = data_blocks + index_blocks;
    if (disk->free_blocks < total_needed) {
        return ALLOC_ERR_NO_SPACE;
    }

    long contig_start = -1;
    if (disk->mechanism == MECH_CONTIGUOUS) {
        contig_start = find_contiguous_run(disk, data_blocks);
        if (contig_start < 0) {
            return ALLOC_ERR_EXT_FRAG;
        }
    }

    int *data_arr = (int *)malloc((size_t)data_blocks * sizeof(int));
    int *idx_arr = (index_blocks > 0) ? (int *)malloc((size_t)index_blocks * sizeof(int)) : NULL;
    if (!data_arr || (index_blocks > 0 && !idx_arr)) {
        free(data_arr);
        free(idx_arr);
        return ALLOC_ERR_INTERNAL;
    }

    if (disk->mechanism == MECH_CONTIGUOUS) {
        for (long i = 0; i < data_blocks; i++) {
            long b = contig_start + i;
            disk->owner_id[b] = file_id;
            disk->next_block[b] = -1;
            data_arr[i] = (int)b;
        }
        out_file->start_block = (int)contig_start;
    } else if (disk->mechanism == MECH_LINKED) {
        pick_free_blocks(disk, file_id, data_blocks, data_arr, 1);
        out_file->start_block = data_arr[0];
    } else {
        pick_free_blocks(disk, file_id, index_blocks, idx_arr, 1);
        pick_free_blocks(disk, file_id, data_blocks, data_arr, 0);
        out_file->start_block = idx_arr[0];
    }

    disk->free_blocks -= total_needed;

    out_file->id = file_id;
    out_file->size_bytes = file_size_bytes;
    out_file->data_blocks_count = data_blocks;
    out_file->index_blocks_count = index_blocks;
    out_file->data_blocks = data_arr;
    out_file->index_blocks = idx_arr;
    out_file->active = 1;

    return ALLOC_OK;
}

static void release_block_list(Disk *disk, const int *blocks, long count) {
    if (!blocks) {
        return;
    }
    for (long i = 0; i < count; i++) {
        int b = blocks[i];
        if (b >= 0 && b < disk->total_blocks && disk->owner_id[b] != -1) {
            disk->owner_id[b] = -1;
            disk->next_block[b] = -1;
            disk->free_blocks++;
        }
    }
}

void disk_free_file(Disk *disk, SimFile *file) {
    if (!disk || !file || !file->active) {
        return;
    }

    release_block_list(disk, file->data_blocks, file->data_blocks_count);
    release_block_list(disk, file->index_blocks, file->index_blocks_count);

    free(file->data_blocks);
    free(file->index_blocks);
    file->data_blocks = NULL;
    file->index_blocks = NULL;
    file->data_blocks_count = 0;
    file->index_blocks_count = 0;
    file->start_block = -1;
    file->active = 0;
}

AccessResult disk_access_logical_pos(const Disk *disk, const SimFile *file, long offset_bytes) {
    AccessResult res = {0, offset_bytes, 0, -1, 0};
    if (!disk || !file || !file->active || offset_bytes < 0 || offset_bytes >= file->size_bytes) {
        return res;
    }

    long usable = disk_usable_bytes_per_block(disk);
    long logical_block = offset_bytes / usable;
    if (logical_block >= file->data_blocks_count) {
        logical_block = file->data_blocks_count - 1;
    }

    res.logical_block = logical_block;
    res.found = 1;

    if (disk->mechanism == MECH_CONTIGUOUS) {
        res.physical_block = file->start_block + (int)logical_block;
        res.disk_accesses = 1;
    } else if (disk->mechanism == MECH_LINKED) {
        int curr = file->start_block;
        int accesses = 1;
        for (long step = 0; step < logical_block && curr != -1; step++) {
            curr = disk->next_block[curr];
            accesses++;
        }
        res.physical_block = curr;
        res.disk_accesses = accesses;
        if (curr == -1) {
            res.found = 0;
        }
    } else {
        long ptrs_per_block = disk_pointers_per_index_block(disk);
        long index_hops = 0;
        if (file->index_blocks_count > 1) {
            index_hops = logical_block / (ptrs_per_block - 1);
            if (index_hops >= file->index_blocks_count) {
                index_hops = file->index_blocks_count - 1;
            }
        }
        res.physical_block = file->data_blocks[logical_block];
        // Bloques indice recorridos + lectura final del bloque de datos
        res.disk_accesses = (int)index_hops + 2;
    }

    return res;
}

void disk_print_file_blocks(const Disk *disk, const SimFile *file) {
    if (!disk || !file || !file->active) {
        return;
    }

    if (disk->mechanism == MECH_CONTIGUOUS) {
        printf("bloques [%d..%d]", file->start_block,
               file->start_block + (int)file->data_blocks_count - 1);
        return;
    }

    if (disk->mechanism == MECH_INDEXED) {
        printf("indice [");
        for (long i = 0; i < file->index_blocks_count; i++) {
            printf("%s%d", (i > 0 ? "->" : ""), file->index_blocks[i]);
        }
        printf("] datos [");
    } else {
        printf("cadena [");
    }

    long limit = (file->data_blocks_count > 10) ? 10 : file->data_blocks_count;
    for (long i = 0; i < limit; i++) {
        printf("%s%d", (i > 0 ? (disk->mechanism == MECH_LINKED ? "->" : ",") : ""),
               file->data_blocks[i]);
    }
    if (file->data_blocks_count > limit) {
        printf(",... (%ld bloques)", file->data_blocks_count);
    }
    printf("]");
}
