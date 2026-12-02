#define _POSIX_C_SOURCE 200809L /* Necesario para sigaction y nanosleep con -std=c17 */

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "disk.h"
#include "simulator.h"

static volatile sig_atomic_t keep_running = 1;

static void handle_sigint(int sig) {
    (void)sig;
    keep_running = 0;
}

typedef struct {
    SimFile *items;
    size_t capacity;
    size_t used_slots;
    size_t active_count;
} FileTable;

static int file_table_init(FileTable *ft, size_t initial_cap) {
    ft->items = (SimFile *)calloc(initial_cap, sizeof(SimFile));
    if (!ft->items) {
        return 0;
    }
    ft->capacity = initial_cap;
    ft->used_slots = 0;
    ft->active_count = 0;
    return 1;
}

static void file_table_destroy(Disk *disk, FileTable *ft) {
    if (!ft->items) {
        return;
    }
    for (size_t i = 0; i < ft->used_slots; i++) {
        if (ft->items[i].active) {
            disk_free_file(disk, &ft->items[i]);
        }
    }
    free(ft->items);
    ft->items = NULL;
    ft->capacity = 0;
    ft->used_slots = 0;
    ft->active_count = 0;
}

static SimFile *file_table_acquire_slot(FileTable *ft) {
    for (size_t i = 0; i < ft->used_slots; i++) {
        if (!ft->items[i].active) {
            return &ft->items[i];
        }
    }

    if (ft->used_slots == ft->capacity) {
        size_t new_cap = ft->capacity * 2;
        SimFile *resized = (SimFile *)realloc(ft->items, new_cap * sizeof(SimFile));
        if (!resized) {
            return NULL;
        }
        for (size_t i = ft->capacity; i < new_cap; i++) {
            resized[i] = (SimFile){0};
        }
        ft->items = resized;
        ft->capacity = new_cap;
    }

    return &ft->items[ft->used_slots++];
}

static SimFile *file_table_pick_random(FileTable *ft) {
    if (ft->active_count == 0) {
        return NULL;
    }
    size_t target = (size_t)(rand() % (int)ft->active_count);
    size_t seen = 0;
    for (size_t i = 0; i < ft->used_slots; i++) {
        if (ft->items[i].active) {
            if (seen == target) {
                return &ft->items[i];
            }
            seen++;
        }
    }
    return NULL;
}

static long rand_range_long(long min_val, long max_val) {
    if (max_val <= min_val) {
        return min_val;
    }
    double u = (double)rand() / ((double)RAND_MAX + 1.0);
    return min_val + (long)(u * (double)(max_val - min_val + 1));
}

static void sleep_ms(int ms) {
    if (ms <= 0) {
        return;
    }
    struct timespec req;
    req.tv_sec = ms / 1000;
    req.tv_nsec = (long)(ms % 1000) * 1000000L;

    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
        if (!keep_running) {
            break;
        }
    }
}

static void record_frag_sample(const Disk *disk, SimStats *stats) {
    DiskMetrics m = disk_get_metrics(disk);
    stats->ext_frag_pct_sum += m.external_frag_pct;
    stats->ext_frag_samples++;
    if (m.external_frag_pct > stats->max_ext_frag_pct) {
        stats->max_ext_frag_pct = m.external_frag_pct;
    }
}

static void print_final_stats(const Disk *disk, const SimStats *stats,
                              const FileTable *ft, long elapsed_sec,
                              AllocStatus stop_reason, long failed_size_bytes,
                              long failed_data_blocks, long failed_index_blocks) {
    DiskMetrics m = disk_get_metrics(disk);
    double used_pct = (m.total_blocks > 0)
                          ? ((double)m.used_blocks / (double)m.total_blocks) * 100.0
                          : 0.0;
    double used_mb = ((double)m.used_blocks * (double)disk->block_size_bytes) / (1024.0 * 1024.0);
    double total_mb = ((double)m.total_blocks * (double)disk->block_size_bytes) / (1024.0 * 1024.0);
    double avg_frag = (stats->ext_frag_samples > 0)
                          ? (stats->ext_frag_pct_sum / (double)stats->ext_frag_samples)
                          : 0.0;

    printf("\n============================================================\n");
    printf("                  FIN DE LA SIMULACION\n");
    printf("============================================================\n");

    if (stop_reason == ALLOC_ERR_EXT_FRAG) {
        printf("Motivo de termino: Fragmentacion externa impide asignar archivo contiguo.\n");
        printf("  Archivo rechazado: %ld bytes (%.2f KB) -> requeria %ld bloques contiguos\n",
               failed_size_bytes, (double)failed_size_bytes / 1024.0, failed_data_blocks);
        printf("  Libres totales: %ld bloques, pero el mayor hueco contiguo es de %ld bloques.\n",
               m.free_blocks, m.largest_free_run);
    } else if (stop_reason == ALLOC_ERR_NO_SPACE) {
        printf("Motivo de termino: Espacio insuficiente en el disco.\n");
        printf("  Archivo rechazado: %ld bytes (%.2f KB) -> requeria %ld+%ld=%ld bloques (libres: %ld)\n",
               failed_size_bytes, (double)failed_size_bytes / 1024.0,
               failed_data_blocks, failed_index_blocks,
               failed_data_blocks + failed_index_blocks, m.free_blocks);
    } else if (!keep_running) {
        printf("Motivo de termino: Interrupcion del usuario (SIGINT).\n");
    } else {
        printf("Motivo de termino: Error interno.\n");
    }

    printf("\n--- Estadisticas Generales ---\n");
    printf("Tiempo total simulado: %ld segundos\n", elapsed_sec);
    printf("Utilizacion del disco: %ld / %ld bloques (%.2f%%) | %.2f / %.2f MB\n",
           m.used_blocks, m.total_blocks, used_pct, used_mb, total_mb);
    printf("Bloques libres al cierre: %ld\n", m.free_blocks);
    printf("Archivos creados: %ld\n", stats->files_created);
    printf("Archivos eliminados: %ld\n", stats->files_deleted);
    printf("Archivos activos al finalizar: %zu\n", ft->active_count);

    printf("\n--- Fragmentacion Externa ---\n");
    printf("Fragmentacion externa final: %ld bloques (%.2f%%)\n",
           m.external_frag_blocks, m.external_frag_pct);
    printf("Huecos libres al cierre: %ld (mayor hueco contiguo: %ld bloques)\n",
           m.free_fragments_count, m.largest_free_run);
    printf("Fragmentacion externa promedio: %.2f%% | Maxima: %.2f%%\n",
           avg_frag, stats->max_ext_frag_pct);

    printf("\n--- Accesos a Disco ---\n");
    if (stats->total_access_ops > 0) {
        double avg_acc = (double)stats->total_disk_accesses / (double)stats->total_access_ops;
        printf("Consultas de acceso realizadas: %ld\n", stats->total_access_ops);
        printf("Total de accesos a bloques: %ld\n", stats->total_disk_accesses);
        printf("Promedio de accesos por localizacion: %.2f\n", avg_acc);
    } else {
        printf("No se alcanzaron a ejecutar accesos aleatorios (ocurren desde t = 30s).\n");
    }
    printf("============================================================\n");
}

int simulator_run(const SimConfig *cfg, int tick_ms, unsigned int seed) {
    Disk *disk = disk_create(cfg);
    if (!disk) {
        fprintf(stderr, "Error: no se pudo inicializar el disco en memoria.\n");
        return 1;
    }

    FileTable ft;
    if (!file_table_init(&ft, 64)) {
        fprintf(stderr, "Error: no se pudo inicializar la tabla de archivos.\n");
        disk_destroy(disk);
        return 1;
    }

    if (seed == 0) {
        seed = (unsigned int)time(NULL);
    }
    srand(seed);

    struct sigaction sa = {0};
    sa.sa_handler = handle_sigint;
    sigaction(SIGINT, &sa, NULL);

    SimStats stats = {0};
    long min_bytes = cfg->min_file_kb * 1024L;
    long max_bytes = cfg->max_file_kb * 1024L;

    printf("\nIniciando simulacion (tick = %d ms, semilla = %u)...\n", tick_ms, seed);
    printf("Creacion cada 2s | Desde t=30s: eliminacion y acceso aleatorio cada 5s.\n\n");

    long elapsed_sec = 0;
    int next_file_id = 1;
    AllocStatus stop_reason = ALLOC_OK;
    long failed_size = 0, failed_data = 0, failed_idx = 0;

    while (keep_running) {
        sleep_ms(tick_ms);
        if (!keep_running) {
            break;
        }
        elapsed_sec++;

        // Desde t=30s, cada 5 segundos se elimina un archivo y se simula un acceso logico
        if (elapsed_sec >= 30 && (elapsed_sec - 30) % 5 == 0) {
            if (ft.active_count > 0) {
                SimFile *victim = file_table_pick_random(&ft);
                int victim_id = victim->id;
                long victim_blocks = victim->data_blocks_count + victim->index_blocks_count;
                disk_free_file(disk, victim);
                ft.active_count--;
                stats.files_deleted++;

                printf("[t=%3lds] ELIMINAR Archivo #%d (%ld bloques liberados)\n",
                       elapsed_sec, victim_id, victim_blocks);
                record_frag_sample(disk, &stats);
            }

            if (ft.active_count > 0) {
                SimFile *target = file_table_pick_random(&ft);
                long offset = rand_range_long(0, target->size_bytes - 1);
                AccessResult acc = disk_access_logical_pos(disk, target, offset);

                if (acc.found) {
                    stats.total_access_ops++;
                    stats.total_disk_accesses += acc.disk_accesses;
                    printf("[t=%3lds] ACCESO   Archivo #%d | Pos. logica: %ld B (bloque logico %ld) -> Bloque fisico: %d | Accesos: %d\n",
                           elapsed_sec, target->id, acc.offset_bytes,
                           acc.logical_block, acc.physical_block, acc.disk_accesses);
                }
            }
            disk_print_metrics(disk);
        }

        // Cada 2 segundos se crea un archivo de tamano aleatorio dentro del rango
        if (elapsed_sec % 2 == 0) {
            long file_size = rand_range_long(min_bytes, max_bytes);
            SimFile *slot = file_table_acquire_slot(&ft);
            if (!slot) {
                stop_reason = ALLOC_ERR_INTERNAL;
                break;
            }

            AllocStatus st = disk_allocate_file(disk, next_file_id, file_size, slot);
            if (st != ALLOC_OK) {
                stop_reason = st;
                failed_size = file_size;
                disk_calc_required_blocks(disk, file_size, &failed_data, &failed_idx);
                break;
            }

            ft.active_count++;
            stats.files_created++;
            next_file_id++;

            printf("[t=%3lds] CREAR    Archivo #%d (%.2f KB / %ld B) -> ",
                   elapsed_sec, slot->id, (double)slot->size_bytes / 1024.0, slot->size_bytes);
            disk_print_file_blocks(disk, slot);
            printf("\n");

            record_frag_sample(disk, &stats);
            disk_print_metrics(disk);
        }
    }

    print_final_stats(disk, &stats, &ft, elapsed_sec, stop_reason,
                      failed_size, failed_data, failed_idx);

    file_table_destroy(disk, &ft);
    disk_destroy(disk);
    return (stop_reason == ALLOC_ERR_INTERNAL) ? 1 : 0;
}
