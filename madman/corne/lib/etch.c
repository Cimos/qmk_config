#include "etch.h"
#include "pcbroute.h"
#include <string.h>

#define W 256
#define H 32
#define ETCH_START 25   // ticks of solid copper before etching
#define ETCH_LEN   150  // ticks to etch away

static uint8_t  fb[W * 4];
static uint8_t  thr[W * H];  // per-pixel etch threshold; 255 = stays (trace)
static uint32_t eseed = 1;

static uint32_t hash3(uint32_t x, uint32_t y, uint32_t z) {
    uint32_t h = x * 73856093u ^ y * 19349663u ^ z * 83492791u ^ eseed;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    return h;
}

static int mask(int x, int y) {
    return (pcb_page(y / 8, 0)[x] >> (y % 8)) & 1;
}

void etch_init(uint32_t seed) {
    eseed = seed ? seed : 1;
    pcb_generate_full(W, eseed);

    // Distance to the nearest copper (chessboard metric, two passes), capped
    uint8_t *d = thr;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) d[y * W + x] = mask(x, y) ? 0 : 255;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t v = d[y * W + x];
            if (x > 0 && d[y * W + x - 1] + 1 < v) v = d[y * W + x - 1] + 1;
            if (y > 0) {
                for (int i = -1; i <= 1; i++)
                    if (x + i >= 0 && x + i < W && d[(y - 1) * W + x + i] + 1 < v) v = d[(y - 1) * W + x + i] + 1;
            }
            d[y * W + x] = v;
        }
    for (int y = H - 1; y >= 0; y--)
        for (int x = W - 1; x >= 0; x--) {
            uint8_t v = d[y * W + x];
            if (x < W - 1 && d[y * W + x + 1] + 1 < v) v = d[y * W + x + 1] + 1;
            if (y < H - 1) {
                for (int i = -1; i <= 1; i++)
                    if (x + i >= 0 && x + i < W && d[(y + 1) * W + x + i] + 1 < v) v = d[(y + 1) * W + x + i] + 1;
            }
            d[y * W + x] = v;
        }

    // Turn distance into the etch level at which the pixel disappears:
    // far copper goes first, copper hugging a trace goes last.
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t dist = d[y * W + x];
            if (dist == 0) { thr[y * W + x] = 255; continue; }
            int t = 250 - (dist > 6 ? 6 : dist) * 38 + (int)(hash3(x, y, 7) & 31) - 16;
            thr[y * W + x] = t < 1 ? 1 : (t > 254 ? 254 : t);
        }
}

void etch_frame(uint16_t tick) {
    int level = tick < ETCH_START ? 0 : (tick - ETCH_START) * 255 / ETCH_LEN;
    if (level > 255) level = 255;
    memset(fb, 0, sizeof fb);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t t  = thr[y * W + x];
            int     on = t == 255 || t > level;
            // fizzing at the etch front
            if (on && t != 255 && t <= level + 10 && (hash3(x, y, tick) & 3) == 0) on = 0;
            if (on) fb[(y / 8) * W + x] |= 1 << (y % 8);
        }
}

const uint8_t *etch_page(uint8_t page, uint16_t x0) { return &fb[page * W + x0]; }
