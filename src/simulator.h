#ifndef SIMULATOR_H
#define SIMULATOR_H

#include "types.h"

int simulator_run(const SimConfig *cfg, int tick_ms, unsigned int seed);

#endif /* SIMULATOR_H */
