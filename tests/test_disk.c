#include <assert.h>
#include <stdio.h>
#include "disk.h"

static void test_contiguous_and_fragmentation(void) {
    printf("=== Prueba 1: Asignacion Contigua y Fragmentacion Externa ===\n");
    SimConfig cfg = {1, 64, MECH_CONTIGUOUS, 64, 512}; /* 1 MB = 16 bloques de 64 KB */
    Disk *d = disk_create(&cfg);
    assert(d != NULL);
    assert(d->total_blocks == 16);

    SimFile f1 = {0}, f2 = {0}, f3 = {0}, f4 = {0};
    assert(disk_allocate_file(d, 1, 4 * 64 * 1024L, &f1) == ALLOC_OK); /* 0..3 */
    assert(disk_allocate_file(d, 2, 4 * 64 * 1024L, &f2) == ALLOC_OK); /* 4..7 */
    assert(disk_allocate_file(d, 3, 4 * 64 * 1024L, &f3) == ALLOC_OK); /* 8..11 */

    disk_free_file(d, &f2); /* Libera 4..7, quedando huecos [4..7] y [12..15] */
    DiskMetrics m = disk_get_metrics(d);
    printf("Tras liberar archivo 2: ");
    disk_print_metrics(d);
    assert(m.free_blocks == 8);
    assert(m.largest_free_run == 4);
    assert(m.free_fragments_count == 2);
    assert(m.external_frag_blocks == 4);

    /* Pide 6 bloques: hay 8 libres en total, pero no contiguos -> falla por fragmentacion externa */
    AllocStatus st = disk_allocate_file(d, 4, 6 * 64 * 1024L, &f4);
    printf("Intento de crear archivo de 6 bloques -> status=%d (esperado %d = EXT_FRAG)\n",
           st, ALLOC_ERR_EXT_FRAG);
    assert(st == ALLOC_ERR_EXT_FRAG);

    AccessResult acc = disk_access_logical_pos(d, &f3, 2 * 64 * 1024L + 100);
    printf("Acceso logico a archivo 3 (bloque logico %ld) -> fisico %d en %d acceso(s)\n\n",
           acc.logical_block, acc.physical_block, acc.disk_accesses);
    assert(acc.found == 1 && acc.logical_block == 2 && acc.physical_block == 10 && acc.disk_accesses == 1);

    disk_free_file(d, &f1);
    disk_free_file(d, &f3);
    assert(d->free_blocks == 16);
    disk_destroy(d);
}

static void test_linked_non_contiguous_and_accesses(void) {
    printf("=== Prueba 2: Asignacion Enlazada (huecos no contiguos y accesos) ===\n");
    SimConfig cfg = {1, 64, MECH_LINKED, 64, 512}; /* 16 bloques de 64 KB */
    Disk *d = disk_create(&cfg);
    assert(d != NULL);

    SimFile f1 = {0}, f2 = {0}, f3 = {0}, f4 = {0};
    assert(disk_allocate_file(d, 1, 200 * 1024L, &f1) == ALLOC_OK); /* 4 bloques */
    assert(disk_allocate_file(d, 2, 200 * 1024L, &f2) == ALLOC_OK); /* 4 bloques */
    assert(disk_allocate_file(d, 3, 200 * 1024L, &f3) == ALLOC_OK); /* 4 bloques */
    disk_free_file(d, &f2);

    /* En enlazada si permite usar bloques repartidos entre [4..7] y [12..15] */
    assert(disk_allocate_file(d, 4, 300 * 1024L, &f4) == ALLOC_OK); /* 5 bloques */
    printf("Archivo 4 asignado: ");
    disk_print_file_blocks(d, &f4);
    printf("\n");

    DiskMetrics m = disk_get_metrics(d);
    assert(m.external_frag_blocks == 0);

    long usable = disk_usable_bytes_per_block(d);
    AccessResult acc0 = disk_access_logical_pos(d, &f4, 10);
    AccessResult acc3 = disk_access_logical_pos(d, &f4, 3 * usable + 10);
    printf("Acceso bloque logico 0 -> fisico %d en %d acceso(s)\n", acc0.physical_block, acc0.disk_accesses);
    printf("Acceso bloque logico 3 -> fisico %d en %d acceso(s)\n\n", acc3.physical_block, acc3.disk_accesses);
    assert(acc0.disk_accesses == 1 && acc0.physical_block == f4.data_blocks[0]);
    assert(acc3.disk_accesses == 4 && acc3.physical_block == f4.data_blocks[3]);

    disk_free_file(d, &f1);
    disk_free_file(d, &f3);
    disk_free_file(d, &f4);
    assert(d->free_blocks == 16);
    disk_destroy(d);
}

static void test_indexed_and_multi_index(void) {
    printf("=== Prueba 3: Asignacion Indexada y Multi-Indice ===\n");
    SimConfig cfg = {1, 1, MECH_INDEXED, 1, 400}; /* 1024 bloques de 1 KB (256 ptrs/bloque) */
    Disk *d = disk_create(&cfg);
    assert(d != NULL);

    SimFile f1 = {0}, f2 = {0};
    assert(disk_allocate_file(d, 1, 10 * 1024L, &f1) == ALLOC_OK); /* 10 datos + 1 indice */
    assert(f1.index_blocks_count == 1);
    AccessResult a1 = disk_access_logical_pos(d, &f1, 5 * 1024L + 10);
    printf("Archivo pequeno (1 indice): fisico %d en %d acceso(s)\n", a1.physical_block, a1.disk_accesses);
    assert(a1.disk_accesses == 2 && a1.physical_block == f1.data_blocks[5]);

    assert(disk_allocate_file(d, 2, 300 * 1024L, &f2) == ALLOC_OK); /* 300 datos + 2 indices */
    assert(f2.index_blocks_count == 2);
    AccessResult a2_first = disk_access_logical_pos(d, &f2, 10 * 1024L);
    AccessResult a2_second = disk_access_logical_pos(d, &f2, 260 * 1024L);
    printf("Archivo grande (2 indices) pos en 1er indice -> %d acceso(s); en 2do indice -> %d acceso(s)\n\n",
           a2_first.disk_accesses, a2_second.disk_accesses);
    assert(a2_first.disk_accesses == 2);
    assert(a2_second.disk_accesses == 3);

    disk_free_file(d, &f1);
    disk_free_file(d, &f2);
    assert(d->free_blocks == 1024);
    disk_destroy(d);
}

int main(void) {
    test_contiguous_and_fragmentation();
    test_linked_non_contiguous_and_accesses();
    test_indexed_and_multi_index();
    printf("Todas las pruebas de disco y mecanismos pasaron correctamente.\n");
    return 0;
}
