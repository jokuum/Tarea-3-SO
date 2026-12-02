# Simulador de Asignacion de Archivos en Disco (Tarea 3 - Sistemas Operativos)

Simulador en C (estandar C17) para entorno UNIX que modela la gestion de almacenamiento secundario mediante los mecanismos de asignacion **contigua**, **enlazada** e **indexada**.

## Requisitos

- Sistema operativo UNIX / Linux
- `gcc` y `make`

## Compilacion y ejecucion

Desde la raiz del repositorio:

```bash
make
./simulador
```

Tambien se puede compilar manualmente con los flags exigidos por la rubrica:

```bash
gcc -Wall -Wextra -std=c17 src/*.c -o simulador -lpthread
./simulador
```

Al iniciar, el programa solicitara por consola:
1. Tamano del disco (en MB).
2. Tamano de cada bloque (en KB).
3. Mecanismo de asignacion (`1` Contigua, `2` Enlazada, `3` Indexada).
4. Tamano minimo y maximo de archivo (en KB) para la generacion aleatoria.

Todos los valores se validan: deben ser enteros positivos, el bloque no puede ser mayor que el disco, el mecanismo debe ser 1, 2 o 3, y el rango de archivos debe cumplir `minimo <= maximo <= tamano del disco`. Si la entrada se cierra (EOF), el programa termina con un mensaje de error.

### Opciones adicionales de ejecucion

El simulador avanza en tiempo real por defecto (1 segundo real por segundo simulado). Si se desea acelerar para pruebas o fijar la semilla aleatoria:

```bash
./simulador --tick-ms 0 --seed 42
```

- `--tick-ms MS`: duracion en milisegundos de cada segundo simulado (por defecto `1000`).
- `--seed N`: semilla fija para reproducir una misma secuencia de archivos.

### Pruebas unitarias y limpieza

```bash
make test    # Ejecuta pruebas sobre los 3 mecanismos y fragmentacion externa
make clean   # Elimina archivos objeto y binarios generados
```

## Como funciona

1. **Disco logico (`src/disk.c`)**:
   - Divide el disco en `(disco_MB * 1024) / bloque_KB` bloques logicos y mantiene un registro de bloques libres/ocupados (`owner_id`) y enlaces entre bloques (`next_block`).
   - Considera punteros de **4 bytes** (`POINTER_SIZE_BYTES`):
     - **Contigua**: asigna bloques consecutivos mediante *First-Fit*. Cada acceso logico toma `1` acceso a disco (`inicio + bloque_logico`).
     - **Enlazada**: descuenta 4 bytes de cada bloque para el puntero al siguiente, por lo que el espacio util es `bloque - 4 bytes`. Localizar un bloque logico `k` recorre la cadena desde el inicio, tomando `k + 1` accesos.
     - **Indexada**: asigna uno o mas bloques indice (encadenados si un archivo supera los punteros de un bloque) aparte de los bloques de datos. Localizar un bloque toma `2` accesos (bloque indice + bloque de datos, o mas si hay varios bloques indice).

2. **Fragmentacion externa**:
   - En asignacion contigua se calcula como los bloques libres que quedan fuera del mayor hueco contiguo disponible (`bloques_libres - mayor_hueco_contiguo`).
   - En asignacion enlazada e indexada es `0`, ya que no requieren bloques contiguos.

3. **Motor de simulacion (`src/simulator.c`)**:
   - **Cada 2 segundos**: crea un archivo de tamano aleatorio dentro del rango configurado.
   - **A partir de los 30 segundos y cada 5 segundos**: elimina un archivo activo al azar (liberando sus bloques) y simula el acceso a una posicion logica aleatoria de otro archivo activo, mostrando su bloque fisico y accesos requeridos.
   - **Termino**: finaliza cuando no hay espacio suficiente para un nuevo archivo o cuando la fragmentacion externa impide la asignacion contigua, mostrando las estadisticas finales (uso del disco, archivos creados/eliminados, fragmentacion externa y promedio de accesos).

## Decisiones de diseno

- **Simulacion por ticks en un solo hilo**: cada iteracion del ciclo principal representa 1 segundo simulado (`sleep` de `--tick-ms` ms). Esto garantiza que los eventos (crear cada 2s, eliminar/acceder cada 5s desde t=30s) ocurran en el orden y momento exactos, sin condiciones de carrera.
- **Representacion del disco**: un arreglo `owner_id` (id del archivo dueno o `-1` si esta libre) y un arreglo `next_block` (siguiente bloque de la cadena, usado por la asignacion enlazada y por la cadena de bloques indice). Ademas, cada archivo guarda la lista de sus bloques de datos e indice, para tener en todo momento su ubicacion en disco.
- **Punteros de 4 bytes**: en enlazada cada bloque pierde 4 bytes para el puntero al siguiente; en indexada un bloque indice almacena `bloque / 4` punteros.
- **Bloques indice encadenados**: si un archivo necesita mas punteros de los que caben en un bloque indice, se encadenan varios bloques indice (esquema enlazado); cada bloque intermedio reserva 1 puntero para apuntar al siguiente indice.
- **Politica First-Fit**: en contigua se usa el primer hueco suficientemente grande; en enlazada e indexada se toman los primeros bloques libres del disco.
- **Costo de acceso**: contigua = 1 acceso (calculo directo `inicio + bloque_logico`); enlazada = `k + 1` accesos (se recorre la cadena real desde el primer bloque); indexada = bloques indice recorridos + 1 acceso al bloque de datos (2 en el caso normal).
- **Fragmentacion externa**: en contigua se mide como `bloques_libres - mayor_hueco_contiguo` (bloques libres que no sirven para el mayor archivo posible), tambien en porcentaje sobre los bloques libres. Se registra tras cada creacion y eliminacion para reportar promedio y maximo. En enlazada e indexada es 0 porque cualquier bloque libre es utilizable.
- **Termino**: si no hay bloques libres suficientes se termina por *espacio insuficiente*; si los hay pero no existe un hueco contiguo del tamano necesario (solo contigua) se termina por *fragmentacion externa*. Tambien se puede interrumpir con `Ctrl+C`, mostrando igualmente las estadisticas.

## Video de demostracion

Enlace: _(agregar link de Drive o YouTube)_

## Estructura del proyecto

- `Makefile`: reglas de compilacion, pruebas y limpieza.
- `src/types.h`: definicion de estructuras de configuracion, archivos, metricas y estadisticas.
- `src/disk.h` / `src/disk.c`: modelo del disco, algoritmos de asignacion, liberacion, traduccion de accesos y fragmentacion.
- `src/simulator.h` / `src/simulator.c`: ciclo temporal de simulacion, tabla dinamica de archivos y reporte final.
- `src/main.c`: lectura/validacion de parametros y punto de entrada.
- `tests/test_disk.c`: pruebas unitarias de los mecanismos de asignacion.
