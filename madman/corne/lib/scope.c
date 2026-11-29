#include "scope.h"
#include <string.h>

#define COLS     256
#define BIT_COLS 4    // columns per UART bit
#define QLEN     512  // pending columns

static uint8_t  wave[COLS / 8];  // 1 = high
static uint8_t  q[QLEN / 8];
static uint16_t q_head, q_len;
static uint8_t  init_done;

static int  getb(const uint8_t *b, int i) { return (b[i / 8] >> (i % 8)) & 1; }
static void setb(uint8_t *b, int i, int v) { if (v) b[i / 8] |= 1 << (i % 8); else b[i / 8] &= ~(1 << (i % 8)); }

static void push_bit(int v) {
    for (int c = 0; c < BIT_COLS && q_len < QLEN; c++) {
        setb(q, (q_head + q_len) % QLEN, v);
        q_len++;
    }
}

void scope_key(uint8_t code) {
    push_bit(0);                                   // start
    for (int i = 0; i < 8; i++) push_bit(code >> i & 1);  // data, LSB first
    push_bit(1);                                   // stop
    push_bit(1);                                   // idle gap
}

void scope_tick(void) {
    if (!init_done) { memset(wave, 0xFF, sizeof wave); init_done = 1; }
    int n = 2 + q_len / 64;  // scroll faster when there is a backlog
    while (n--) {
        for (int i = 0; i < COLS - 1; i++) setb(wave, i, getb(wave, i + 1));
        int v = 1;
        if (q_len) { v = getb(q, q_head); q_head = (q_head + 1) % QLEN; q_len--; }
        setb(wave, COLS - 1, v);
    }
}

void scope_get_half(uint8_t half, uint8_t out[16]) {
    if (!init_done) { memset(wave, 0xFF, sizeof wave); init_done = 1; }
    memcpy(out, &wave[half * 16], 16);
}

#define Y_HIGH 6
#define Y_LOW  25

static void px(uint8_t *o, int x, int y) { o[(y / 8) * 128 + x] |= 1 << (y % 8); }

void scope_draw(const uint8_t bits[16], uint8_t out[512]) {
    memset(out, 0, 512);
    // graticule: dots on a 16x8 grid, dotted centre line
    for (int x = 0; x < 128; x += 16)
        for (int y = 0; y < 32; y += 4) px(out, x, y);
    for (int x = 0; x < 128; x += 4) px(out, x, 16);
    // trace
    int prev = getb(bits, 0);
    for (int x = 0; x < 128; x++) {
        int v = getb(bits, x);
        if (v != prev)
            for (int y = Y_HIGH; y <= Y_LOW; y++) px(out, x, y);
        px(out, x, v ? Y_HIGH : Y_LOW);
        prev = v;
    }
}
