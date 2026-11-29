#pragma once
#include <stdint.h>

// Scope / logic analyser: a 256-column trace scrolling right to left across
// both screens. Each key press is sent as a UART frame (start bit, 8 data bits
// LSB first, stop bit). The USB half owns the trace and sends the other half
// its 128 columns as 16 bytes.
void scope_key(uint8_t code);
void scope_tick(void);
// Columns half*128 .. half*128+127 as bits (bit i of byte i/8 = column level)
void scope_get_half(uint8_t half, uint8_t out[16]);
// Draw one screen (128x32, SSD1306 page order) from its 16 bytes of levels
void scope_draw(const uint8_t bits[16], uint8_t out[512]);
