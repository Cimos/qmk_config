/*
Copyright 2019 @foostan
Copyright 2020 Drashna Jaelre <@drashna>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "quantum.h"
#include "split_util.h"
#include "print.h"
#include "transactions.h"
#ifdef VIA_ENABLE
#    include "raw_hid.h"
#endif
#include "lib/pcbroute.h"
#include "lib/etch.h"
#include "lib/scope.h"

typedef union {
    bool oled_enable;
} mad_corne_oled_sync_t;

static uint32_t _oled_one_second_timer = 0;
static uint32_t _elapsed_one_second = 0;
static mad_corne_oled_sync_t g_mad_corne_oled_sync = {0};

// -----------------------------------------------------------------------------
// -----------------------------------------------------------------------------

#define ONE_SEC     (1000)
#define ONE_MIN     (60*ONE_SEC)


#ifdef CONSOLE_ENABLE
#undef OLED_TIMEOUT
#define OLED_TIMEOUT 5*ONE_SEC
#else
#undef OLED_TIMEOUT
#define OLED_TIMEOUT (5*ONE_MIN)
#endif


void oled_sync(uint8_t in_buflen, const void* in_data, uint8_t out_buflen, void* out_data) {
    memcpy(&g_mad_corne_oled_sync, in_data, sizeof(mad_corne_oled_sync_t));
}

// Screen designs. The USB half runs the show and sends the other half a
// small sync message every frame: which design, its seed and tick count, and
// (for the scope) the other screen's 128 columns of trace. PCB and etch are
// deterministic from seed and tick, so the other half redraws them itself and
// both screens show one 256px-wide picture.
enum { SCENE_PCB, SCENE_ETCH, SCENE_SCOPE, SCENE_COUNT };

typedef struct __attribute__((packed)) {
    uint8_t  scene;
    uint32_t seed;
    uint32_t tick;
    uint8_t  wave[16];
} scene_sync_t;

static scene_sync_t scene_remote;
static bool         scene_remote_valid = false;
static uint8_t      scene_chosen       = SCENE_PCB;  // USB half: selected design
static uint8_t      scene_shown        = SCENE_PCB;  // design on screen now
static uint8_t      pcb_key_budget     = 0;          // ticks earned by key presses

void scene_sync(uint8_t in_buflen, const void* in_data, uint8_t out_buflen, void* out_data) {
    if (in_buflen == sizeof(scene_sync_t)) {
        memcpy(&scene_remote, in_data, sizeof(scene_sync_t));
        scene_remote_valid = true;
    }
}

void keyboard_post_init_user(void) {

    transaction_register_rpc(KEYBOARD_OLED_SYNC, oled_sync);
    transaction_register_rpc(KEYBOARD_PCB_SYNC, scene_sync);
    scene_chosen = eeconfig_read_kb() % SCENE_COUNT;


#ifdef CONSOLE_ENABLE
    debug_enable=true;
    debug_matrix=true;
    debug_keyboard=true;
#endif
}

__attribute__((weak)) const keypos_t PROGMEM hand_swap_config[MATRIX_ROWS][MATRIX_COLS] = {
    // Left
    {{0, 4}, {1, 4}, {2, 4}, {3, 4}, {4, 4}, {5, 4}},
    {{0, 5}, {1, 5}, {2, 5}, {3, 5}, {4, 5}, {5, 5}},
    {{0, 6}, {1, 6}, {2, 6}, {3, 6}, {4, 6}, {5, 6}},
    {{0, 7}, {1, 7}, {2, 7}, {3, 7}, {4, 7}, {5, 7}},
    // Right
    {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}},
    {{0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}},
    {{0, 2}, {1, 2}, {2, 2}, {3, 2}, {4, 2}, {5, 2}},
    {{0, 3}, {1, 3}, {2, 3}, {3, 3}, {4, 3}, {5, 3}}
};

oled_rotation_t oled_init_user(oled_rotation_t rotation) {
    _oled_one_second_timer = timer_read32();
    _elapsed_one_second = timer_elapsed32(_oled_one_second_timer);
    return rotation;
}


static bool once_per_second(void){
    if(!is_keyboard_master()){
    return false;
    }

    _elapsed_one_second = timer_elapsed32(_oled_one_second_timer);
    if (_elapsed_one_second < (uint32_t)1000){
        return false;
    }
    _oled_one_second_timer = timer_read32();

#ifdef CONSOLE_ENABLE
    uprintf("elapsed_input_activity_ms %lu\n", timer_elapsed32(last_input_activity_time()));
    uprintf("Is left keyboard: %d\n", is_keyboard_left());
    uprintf("Is Master Keyboard: %d\n", is_keyboard_master());
#endif

    if (timer_elapsed32(last_input_activity_time()) > OLED_TIMEOUT) {
        g_mad_corne_oled_sync.oled_enable=false;
    } else {
        g_mad_corne_oled_sync.oled_enable=true;
    }

    transaction_rpc_send(KEYBOARD_OLED_SYNC, sizeof(mad_corne_oled_sync_t), &g_mad_corne_oled_sync);

    return true;
}

// Popup: when the layer or Caps Lock changes, both screens show it for a
// second as a vertical label (rotated +90, reading top to bottom) in an
// inverted strip at the base of each screen (x = 0, which is the physical
// bottom on both halves since the screens are mounted sideways).
#define POPUP_MS     1000
#define POPUP_STRIP  10  // strip width in pixels
#define POPUP_PITCH  6   // pixels per character along the strip

// 5x7 glyphs, column bytes with bit 0 at the top of the letter
static uint8_t popup_glyph(char ch, uint8_t col) {
    static const struct { char c; uint8_t g[5]; } font[] = {
        {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}}, {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
        {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}}, {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
        {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}}, {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
        {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}}, {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
        {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}}, {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
        {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}}, {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
        {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}}, {'+', {0x08, 0x08, 0x3E, 0x08, 0x08}},
        {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
    };
    for (uint8_t i = 0; i < ARRAY_SIZE(font); i++)
        if (font[i].c == ch) return font[i].g[col];
    return 0;
}

static void draw_vertical_label(const char *text) {
    uint8_t x0  = 0;  // x = 0 is the physical bottom of both screens
    uint8_t len = strlen(text);
    uint8_t y0  = (32 - (len * POPUP_PITCH - 1)) / 2;

    for (uint8_t x = x0; x < x0 + POPUP_STRIP; x++)
        for (uint8_t y = 0; y < 32; y++) oled_write_pixel(x, y, true);

    // Rotated +90: a glyph pixel at (col, row) lands at
    // x = right side of the strip minus row, y = along the strip plus col.
    for (uint8_t i = 0; i < len; i++)
        for (uint8_t col = 0; col < 5; col++) {
            uint8_t bits = popup_glyph(text[i], col);
            for (uint8_t row = 0; row < 7; row++)
                if (bits >> row & 1)
                    oled_write_pixel(x0 + POPUP_STRIP - 2 - row, y0 + i * POPUP_PITCH + col, false);
        }
}

static void render_popup(void) {
    static uint8_t     last_layer = 0;
    static bool        last_caps  = false;
    static uint32_t    shown_at   = 0;
    static bool        showing    = false;
    static const char *text       = NULL;

    uint8_t layer = get_highest_layer(layer_state);
    bool    caps  = host_keyboard_led_state().caps_lock;
    if (layer != last_layer) {
        static const char *const names[] = {"BASE", "LOWER", "RAISE", "ADJ"};
        text     = layer < ARRAY_SIZE(names) ? names[layer] : "L";
        showing  = true;
        shown_at = timer_read32();
    } else if (caps != last_caps) {
        text     = caps ? "CAP+" : "CAP-";
        showing  = true;
        shown_at = timer_read32();
    }
    last_layer = layer;
    last_caps  = caps;

    if (showing && timer_elapsed32(shown_at) < POPUP_MS) {
        draw_vertical_label(text);
    } else {
        showing = false;
    }
}

// One 256px-wide picture split across the two screens (left x 0-127, right
// x 128-255). Designs: PCB auto-router, etch reveal, scope trace.
#define PCB_WIDTH        256
#define SCENE_TICK_MS    40   // frame tick; full routing speed while typing
#define PCB_IDLE_TICK_MS 200  // slow constant routing pace when idle
#define PCB_STEPS        2
#define PCB_CATCHUP      64   // most ticks the other half replays per frame

static uint32_t next_seed(uint32_t seed) {
    seed = (seed * 1664525u + 1013904223u) ^ timer_read32();
    return seed ? seed : 1;
}

static void render_scene(void) {
    static uint8_t  cur     = 0xFF;
    static bool     started = false;
    static uint32_t seed    = 1;
    static uint32_t tick    = 0;
    static uint32_t last    = 0;
    static uint8_t  scope_screen[512];

    bool master = is_keyboard_master();
    if (!master && !scene_remote_valid) return;

    uint8_t want = master ? scene_chosen : scene_remote.scene;
    if (want >= SCENE_COUNT) want = SCENE_PCB;
    if (want != cur) {
        cur     = want;
        started = false;
        tick    = 0;
    }
    scene_shown = cur;

    if (master) {
        bool due = timer_elapsed32(last) >= SCENE_TICK_MS;
        switch (cur) {
            case SCENE_PCB:
                if (!started || pcb_done()) {
                    seed = next_seed(seed);
                    pcb_init(PCB_WIDTH, seed);
                    tick    = 0;
                    started = true;
                }
                // Routing creeps along on its own and runs at full speed while
                // key presses are banked; pause, wipe and banner run on time.
                if (due && pcb_is_routing() && !pcb_key_budget) {
                    due = timer_elapsed32(last) >= PCB_IDLE_TICK_MS;
                }
                if (due) {
                    if (pcb_is_routing() && pcb_key_budget) pcb_key_budget--;
                    pcb_tick(PCB_STEPS);
                    tick++;
                }
                break;
            case SCENE_ETCH:
                if (!started || tick >= ETCH_TICKS) {
                    seed = next_seed(seed);
                    etch_init(seed);
                    tick    = 0;
                    started = true;
                    etch_frame(tick);
                }
                if (due) etch_frame(++tick);
                break;
            case SCENE_SCOPE:
                if (due) scope_tick();
                break;
        }
        if (due) {
            last             = timer_read32();
            scene_sync_t msg = {.scene = cur, .seed = seed, .tick = tick};
            if (cur == SCENE_SCOPE) scope_get_half(is_keyboard_left() ? 1 : 0, msg.wave);
            transaction_rpc_send(KEYBOARD_PCB_SYNC, sizeof(msg), &msg);
        }
    } else {
        switch (cur) {
            case SCENE_PCB:
                // New board, or we got ahead somehow: start over from the seed
                if (!started || scene_remote.seed != seed || scene_remote.tick < tick) {
                    seed = scene_remote.seed;
                    pcb_init(PCB_WIDTH, seed);
                    tick    = 0;
                    started = true;
                }
                for (uint8_t n = 0; tick < scene_remote.tick && n < PCB_CATCHUP; n++) {
                    pcb_tick(PCB_STEPS);
                    tick++;
                }
                break;
            case SCENE_ETCH:
                if (!started || scene_remote.seed != seed) {
                    seed = scene_remote.seed;
                    etch_init(seed);
                    started = true;
                    tick    = UINT32_MAX;
                }
                if (scene_remote.tick != tick) {
                    tick = scene_remote.tick;
                    etch_frame(tick);
                }
                break;
            case SCENE_SCOPE:
                break;
        }
    }

    uint16_t x0 = is_keyboard_left() ? 0 : 128;
    if (cur == SCENE_SCOPE) {
        uint8_t bits[16];
        if (master) scope_get_half(is_keyboard_left() ? 0 : 1, bits);
        else memcpy(bits, scene_remote.wave, sizeof bits);
        scope_draw(bits, scope_screen);
    }
    for (uint8_t page = 0; page < PCB_PAGES; page++) {
        const uint8_t *row = cur == SCENE_SCOPE ? &scope_screen[page * 128]
                           : cur == SCENE_ETCH  ? etch_page(page, x0)
                                                : pcb_page(page, x0);
        oled_set_cursor(0, page);
        oled_write_raw((const char *)row, 128);
    }
    render_popup();
}

bool oled_task_kb(void) {
    if (!oled_task_user()) {
        return false;
    }

    if(once_per_second()) {
#ifdef CONSOLE_ENABLE
        print("One second has past\n");
#endif
    }

    if (g_mad_corne_oled_sync.oled_enable){
        if(!is_oled_on()){
            oled_init(OLED_ROTATION_0);
            oled_on();
        }

        render_scene();
    } else {
        oled_clear();
    }

    return false;
}


bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
    // QK_KB_0 cycles the screen design (PCB, etch, scope); remembered in EEPROM
    if (keycode == QK_KB_0) {
        if (record->event.pressed) {
            scene_chosen = (scene_chosen + 1) % SCENE_COUNT;
            eeconfig_update_kb(scene_chosen);
        }
        return false;
    }
    if (record->event.pressed) {
        // Type to route: each key press lays the next bit of trace
        if (pcb_key_budget < 40) pcb_key_budget += 2;
        // Scope: each key press goes out as a UART frame of its key code
        scope_key(keycode & 0xFF);
    }
    return process_record_user(keycode, record);
}

bool rgb_matrix_indicators_kb(void) {
    if (!rgb_matrix_indicators_user()) {
        return false;
    }

    if (host_keyboard_led_state().caps_lock && !is_keyboard_left()) {
        rgb_matrix_set_color(53, 0xFF, 0xFF, 0xFF);
    }
    return true;
}

#ifdef VIA_ENABLE
// Lets the PC put the keyboard into the RP2040 bootloader over raw HID,
// so updates need no BOOT button. VIA command 0x0B (bootloader jump) is
// unused by QMK; require "BL" after it so stray packets cannot trigger it.
bool via_command_kb(uint8_t *data, uint8_t length) {
    if (data[0] == 0x0B && data[1] == 'B' && data[2] == 'L') {
        raw_hid_send(data, length);
        wait_ms(50);
        reset_keyboard();
        return true;
    }
    return false;
}
#endif

// Layer colours: on any layer above BASE, keys that do something on that
// layer light in the layer's colour and unused keys go dark. Brightness
// follows the current RGB brightness. Underglow keeps its animation.
static const hsv_t layer_colour[] = {
    [1] = {HSV_BLUE},
    [2] = {HSV_GREEN},
    [3] = {HSV_RED},
};

bool rgb_matrix_indicators_advanced_kb(uint8_t led_min, uint8_t led_max) {
    if (!rgb_matrix_indicators_advanced_user(led_min, led_max)) {
        return false;
    }

    // All LEDs flash white with the DRONE DADDY banner
    if (scene_shown == SCENE_PCB && pcb_banner_lit()) {
        uint8_t v = rgb_matrix_get_val();
        for (uint8_t i = led_min; i < led_max; i++) rgb_matrix_set_color(i, v, v, v);
        return true;
    }

    uint8_t layer = get_highest_layer(layer_state);
    if (layer == 0 || layer >= ARRAY_SIZE(layer_colour)) {
        return true;
    }

    hsv_t hsv = layer_colour[layer];
    hsv.v     = rgb_matrix_get_val();
    rgb_t rgb = hsv_to_rgb(hsv);

    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            uint8_t led = g_led_config.matrix_co[row][col];
            if (led == NO_LED || led < led_min || led >= led_max) {
                continue;
            }
            uint16_t kc = keymap_key_to_keycode(layer, (keypos_t){.row = row, .col = col});
            if (kc > KC_TRANSPARENT) {
                rgb_matrix_set_color(led, rgb.r, rgb.g, rgb.b);
            } else {
                rgb_matrix_set_color(led, 0, 0, 0);
            }
        }
    }
    return true;
}

