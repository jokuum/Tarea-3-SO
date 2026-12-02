#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "types.h"
#include "disk.h"
#include "simulator.h"

static void clear_input_buffer(void) {
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {
    }
}

/* Si la entrada estandar se cierra (Ctrl+D), se termina en vez de quedar en un ciclo infinito */
static void exit_if_eof(void) {
    if (feof(stdin)) {
        printf("\n[Error] Entrada finalizada (EOF). Saliendo.\n");
        exit(1);
    }
}

static long read_positive_long(const char *prompt, long min_val) {
    long value = 0;
    while (1) {
        printf("%s", prompt);
        if (scanf("%ld", &value) == 1 && value >= min_val) {
            clear_input_buffer();
            return value;
        }
        exit_if_eof();
        clear_input_buffer();
        printf("  [Error] Ingrese un numero entero valido (>= %ld).\n", min_val);
    }
}

static AllocationMechanism read_mechanism(void) {
    int choice = 0;
    while (1) {
        printf("Mecanismo de asignacion:\n");
        printf("  1. Contigua\n");
        printf("  2. Enlazada\n");
        printf("  3. Indexada\n");
        printf("Seleccione una opcion (1-3): ");
        if (scanf("%d", &choice) == 1 && choice >= 1 && choice <= 3) {
            clear_input_buffer();
            return (AllocationMechanism)choice;
        }
        exit_if_eof();
        clear_input_buffer();
        printf("  [Error] Opcion invalida. Elija 1, 2 o 3.\n");
    }
}

static const char *mechanism_name(AllocationMechanism mech) {
    switch (mech) {
        case MECH_CONTIGUOUS: return "Contigua";
        case MECH_LINKED:     return "Enlazada";
        case MECH_INDEXED:    return "Indexada";
        default:              return "Desconocido";
    }
}

static SimConfig read_config(void) {
    SimConfig cfg;

    printf("=== Simulador de Asignacion de Archivos en Disco ===\n\n");

    cfg.disk_size_mb = read_positive_long("Tamano del disco (MB): ", 1);

    while (1) {
        cfg.block_size_kb = read_positive_long("Tamano de cada bloque (KB): ", 1);
        long total_blocks = (cfg.disk_size_mb * 1024L) / cfg.block_size_kb;
        if (total_blocks >= 1) {
            break;
        }
        printf("  [Error] El bloque (%ld KB) es mayor que el disco (%ld MB).\n",
               cfg.block_size_kb, cfg.disk_size_mb);
    }

    cfg.mechanism = read_mechanism();

    long disk_kb = cfg.disk_size_mb * 1024L;
    while (1) {
        cfg.min_file_kb = read_positive_long("Tamano minimo de archivo (KB): ", 1);
        if (cfg.min_file_kb <= disk_kb) {
            break;
        }
        printf("  [Error] El minimo (%ld KB) no puede superar el tamano del disco (%ld KB).\n",
               cfg.min_file_kb, disk_kb);
    }
    while (1) {
        cfg.max_file_kb = read_positive_long("Tamano maximo de archivo (KB): ", cfg.min_file_kb);
        if (cfg.max_file_kb >= cfg.min_file_kb && cfg.max_file_kb <= disk_kb) {
            break;
        }
        printf("  [Error] El maximo debe estar entre %ld KB y %ld KB (tamano del disco).\n",
               cfg.min_file_kb, disk_kb);
    }

    return cfg;
}

int main(int argc, char **argv) {
    int tick_ms = 1000;
    unsigned int seed = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--tick-ms") == 0 && i + 1 < argc) {
            tick_ms = atoi(argv[++i]);
            if (tick_ms < 0) {
                tick_ms = 0;
            }
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            seed = (unsigned int)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Uso: %s [--tick-ms MS] [--seed N]\n", argv[0]);
            printf("  --tick-ms MS  Duracion de 1 segundo simulado en milisegundos (default: 1000)\n");
            printf("  --seed N      Semilla aleatoria fija para reproducir ejecuciones\n");
            return 0;
        }
    }

    SimConfig cfg = read_config();
    long total_blocks = (cfg.disk_size_mb * 1024L) / cfg.block_size_kb;
    long block_bytes = cfg.block_size_kb * 1024L;

    printf("\n--- Configuracion Cargada ---\n");
    printf("Disco: %ld MB (%ld bloques de %ld KB / %ld bytes)\n",
           cfg.disk_size_mb, total_blocks, cfg.block_size_kb, block_bytes);
    printf("Mecanismo: %s\n", mechanism_name(cfg.mechanism));
    printf("Rango de archivos: %ld KB - %ld KB\n", cfg.min_file_kb, cfg.max_file_kb);
    printf("Tamano de puntero considerado: %ld bytes\n", POINTER_SIZE_BYTES);

    return simulator_run(&cfg, tick_ms, seed);
}
