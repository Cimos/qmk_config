#pragma once
#include <stdint.h>

// Etch reveal: a board starts as solid copper, then the copper dissolves away
// (furthest from the traces first, fizzing at the edge) to leave the routed
// board. A pure function of seed and tick, so both halves draw the same frame.
#define ETCH_TICKS 330  // one board: hold, etch, hold finished

void           etch_init(uint32_t seed);
void           etch_frame(uint16_t tick);
const uint8_t *etch_page(uint8_t page, uint16_t x0);
