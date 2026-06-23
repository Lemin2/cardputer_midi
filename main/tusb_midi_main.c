/*
 * SPDX-FileCopyrightText: 2019 Ha Thach (tinyusb.org)
 *
 * SPDX-License-Identifier: MIT
 *
 * SPDX-FileContributor: 2022-2025 Espressif Systems (Shanghai) CO LTD
 */

#include <stdbool.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/uart.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"

static const char *TAG = "example";

// Cardputer peripheral pins
#define PIN_LCD_BL   GPIO_NUM_38
#define PIN_LCD_RST  GPIO_NUM_33
#define PIN_LCD_DC   GPIO_NUM_34
#define PIN_LCD_MOSI GPIO_NUM_35
#define PIN_LCD_SCLK GPIO_NUM_36
#define PIN_LCD_CS   GPIO_NUM_37

#define PIN_KBD_A0   GPIO_NUM_8
#define PIN_KBD_A1   GPIO_NUM_9
#define PIN_KBD_A2   GPIO_NUM_11

// Cardputer HY2.0 port (PORT.A in M5 ecosystem)
#define PIN_PORTA_TX GPIO_NUM_2
#define PIN_PORTA_RX GPIO_NUM_1

static const gpio_num_t s_keyboard_cols[] = {
    GPIO_NUM_13, GPIO_NUM_15, GPIO_NUM_3, GPIO_NUM_4, GPIO_NUM_5, GPIO_NUM_6, GPIO_NUM_7
};

#define LCD_WIDTH   240
#define LCD_HEIGHT  135
#define LCD_BPP     16
#define LCD_HOST    SPI2_HOST

#define COLOR_BLACK 0x0000
#define COLOR_WHITE 0xFFFF
#define COLOR_GREEN 0x07E0
#define COLOR_RED   0xF800

// Basic MIDI Messages
#define NOTE_OFF 0x80
#define NOTE_ON  0x90

#define MIDI_SYNTH_UART       UART_NUM_1
#define MIDI_SYNTH_BAUD_RATE  31250
#define MIDI_SYNTH_TX_BUF_LEN 256
#define MIDI_SYNTH_RX_BUF_LEN 512

typedef struct {
    bool usb_mounted;
    uint32_t tx_count;
    uint32_t rx_count;
    uint8_t last_tx_note;
    uint8_t last_rx_note;
    bool key_pressed;
    uint8_t last_key_row;
    uint8_t last_key_col;
} midi_status_t;

static midi_status_t s_status = {
    .last_tx_note = 0xFF,
    .last_rx_note = 0xFF,
    .last_key_row = 0xFF,
    .last_key_col = 0xFF,
};
static portMUX_TYPE s_status_mux = portMUX_INITIALIZER_UNLOCKED;

static esp_lcd_panel_handle_t s_lcd_panel = NULL;
static uint16_t s_framebuffer[LCD_WIDTH * LCD_HEIGHT];

/** Helper defines **/

// Interface counter
enum interface_count {
#if CFG_TUD_MIDI
    ITF_NUM_MIDI = 0,
    ITF_NUM_MIDI_STREAMING,
#endif
    ITF_COUNT
};

// USB Endpoint numbers
enum usb_endpoints {
    // Available USB Endpoints: 5 IN/OUT EPs and 1 IN EP
    EP_EMPTY = 0,
#if CFG_TUD_MIDI
    EPNUM_MIDI,
#endif
};

/** TinyUSB descriptors **/

#define TUSB_DESCRIPTOR_TOTAL_LEN (TUD_CONFIG_DESC_LEN + CFG_TUD_MIDI * TUD_MIDI_DESC_LEN)

/**
 * @brief String descriptor
 */
static const char *s_str_desc[5] = {
    // array of pointer to string descriptors
    (char[]){0x09, 0x04},  // 0: is supported language is English (0x0409)
    "M5Stack",             // 1: Manufacturer
    "Cardputer MIDI",      // 2: Product
    "123456",              // 3: Serials, should use chip ID
    "Cardputer MIDI",      // 4: MIDI
};

/**
 * @brief Configuration descriptor
 *
 * This is a simple configuration descriptor that defines 1 configuration and a MIDI interface
 */
static const uint8_t s_midi_cfg_desc[] = {
    // Configuration number, interface count, string index, total length, attribute, power in mA
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, TUSB_DESCRIPTOR_TOTAL_LEN, 0, 100),

    // Interface number, string index, EP Out & EP In address, EP size
    TUD_MIDI_DESCRIPTOR(ITF_NUM_MIDI, 4, EPNUM_MIDI, (0x80 | EPNUM_MIDI), 64),
};

#if (TUD_OPT_HIGH_SPEED)
/**
 * @brief High Speed configuration descriptor
 *
 * This is a simple configuration descriptor that defines 1 configuration and a MIDI interface
 */
static const uint8_t s_midi_hs_cfg_desc[] = {
    // Configuration number, interface count, string index, total length, attribute, power in mA
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, TUSB_DESCRIPTOR_TOTAL_LEN, 0, 100),

    // Interface number, string index, EP Out & EP In address, EP size
    TUD_MIDI_DESCRIPTOR(ITF_NUM_MIDI, 4, EPNUM_MIDI, (0x80 | EPNUM_MIDI), 512),
};
#endif // TUD_OPT_HIGH_SPEED

static void status_set_usb_mounted(bool mounted)
{
    taskENTER_CRITICAL(&s_status_mux);
    s_status.usb_mounted = mounted;
    taskEXIT_CRITICAL(&s_status_mux);
}

static void status_record_tx_note(uint8_t note)
{
    taskENTER_CRITICAL(&s_status_mux);
    s_status.tx_count++;
    s_status.last_tx_note = note;
    taskEXIT_CRITICAL(&s_status_mux);
}

static void status_record_rx_note(uint8_t note)
{
    taskENTER_CRITICAL(&s_status_mux);
    s_status.rx_count++;
    s_status.last_rx_note = note;
    taskEXIT_CRITICAL(&s_status_mux);
}

typedef struct {
    const char *base;
    const char *shifted;
} key_label_t;

static const key_label_t s_keymap[4][14] = {
    {
        {"`", "~"}, {"1", "!"}, {"2", "@"}, {"3", "#"}, {"4", "$"},
        {"5", "%"}, {"6", "^"}, {"7", "&"}, {"8", "*"}, {"9", "("},
        {"0", ")"}, {"-", "_"}, {"=", "+"}, {"Backspace", "Backspace"},
    },
    {
        {"Tab", "Tab"}, {"q", "Q"}, {"w", "W"}, {"e", "E"}, {"r", "R"},
        {"t", "T"}, {"y", "Y"}, {"u", "U"}, {"i", "I"}, {"o", "O"},
        {"p", "P"}, {"[", "{"}, {"]", "}"}, {"\\", "|"},
    },
    {
        {"Fn", "Fn"}, {"Shift", "Shift"}, {"a", "A"}, {"s", "S"}, {"d", "D"},
        {"f", "F"}, {"g", "G"}, {"h", "H"}, {"j", "J"}, {"k", "K"},
        {"l", "L"}, {";", ":"}, {"'", "\""}, {"Enter", "Enter"},
    },
    {
        {"Ctrl", "Ctrl"}, {"Opt", "Opt"}, {"Alt", "Alt"}, {"z", "Z"},
        {"x", "X"}, {"c", "C"}, {"v", "V"}, {"b", "B"}, {"n", "N"},
        {"m", "M"}, {",", "<"}, {".", ">"}, {"/", "?"}, {"Space", "Space"},
    },
};

#define KEY_ROW_COUNT 4
#define KEY_COL_COUNT 14
#define KEY_COUNT (KEY_ROW_COUNT * KEY_COL_COUNT)

enum {
    KEY_FN_ROW = 2,
    KEY_FN_COL = 0,
    KEY_SHIFT_ROW = 2,
    KEY_SHIFT_COL = 1,
    KEY_TAB_ROW = 1,
    KEY_TAB_COL = 0,
    KEY_CTRL_ROW = 3,
    KEY_CTRL_COL = 0,
    KEY_SPACE_ROW = 3,
    KEY_SPACE_COL = 13,
    KEY_ENTER_ROW = 2,
    KEY_ENTER_COL = 13,
    KEY_BACKSPACE_ROW = 0,
    KEY_BACKSPACE_COL = 13,
};

typedef struct {
    uint8_t program;
    uint8_t volume;
    uint8_t expression;
    uint8_t pan;
    uint8_t reverb;
    uint8_t chorus;
    uint8_t vibrato;
    uint8_t sustain;
    bool mute;
    bool solo;
    uint8_t active_notes;
    int16_t pitch_bend;
} midi_channel_state_t;

typedef struct {
    uint8_t master_volume;
    int8_t transpose;
    int8_t octave;
    uint8_t velocity;
    uint8_t selected_channel;
    uint8_t view_page;
    uint8_t custom_cc_num;
    uint8_t custom_cc_value;
} midi_ui_state_t;

static midi_channel_state_t s_channels[16];
static midi_ui_state_t s_ui = {
    .master_volume = 100,
    .transpose = 0,
    .octave = 0,
    .velocity = 100,
    .selected_channel = 0,
    .view_page = 0,
    .custom_cc_num = 74,
    .custom_cc_value = 64,
};
static uint64_t s_prev_key_mask;
static uint8_t s_key_note[KEY_COUNT];
static uint8_t s_key_channel[KEY_COUNT];

static void fb_clear(uint16_t color);
static void fb_draw_text(int x, int y, const char *text, uint16_t color, uint8_t scale);
static void keyboard_set_row(uint8_t row);

static int key_index(int row, int col)
{
    return row * KEY_COL_COUNT + col;
}

static const key_label_t *key_at(int row, int col)
{
    return &s_keymap[row][col];
}

static bool key_is_down(uint64_t mask, int row, int col)
{
    return (mask & ((uint64_t)1 << key_index(row, col))) != 0;
}

static bool key_is_letter_label(const char *label)
{
    return label && label[0] && !label[1] && isalpha((unsigned char)label[0]);
}

static uint8_t clamp_u8(int value)
{
    if (value < 0) {
        return 0;
    }
    if (value > 127) {
        return 127;
    }
    return (uint8_t)value;
}

static bool channel_audible(uint8_t ch)
{
    bool solo_seen = false;
    for (size_t i = 0; i < 16; i++) {
        if (s_channels[i].solo) {
            solo_seen = true;
            break;
        }
    }
    if (solo_seen) {
        return s_channels[ch].solo;
    }
    return !s_channels[ch].mute;
}

static void midi_usb_write(const uint8_t *data, size_t len)
{
    if (tud_midi_mounted()) {
        tud_midi_stream_write(0, data, len);
    }
}

static void midi_porta_write(const uint8_t *data, size_t len)
{
    const int written = uart_write_bytes(MIDI_SYNTH_UART, data, len);
    if (written != (int)len) {
        ESP_LOGW(TAG, "PORT.A short write: %d", written);
    }
}

static void midi_write_both(const uint8_t *data, size_t len)
{
    midi_porta_write(data, len);
    midi_usb_write(data, len);
}

static void midi_send_cc(uint8_t channel, uint8_t cc, uint8_t value)
{
    const uint8_t msg[3] = {0xB0 | (channel & 0x0F), cc, value};
    midi_write_both(msg, sizeof(msg));
}

static void midi_send_program(uint8_t channel, uint8_t program)
{
    const uint8_t msg[2] = {0xC0 | (channel & 0x0F), program};
    midi_write_both(msg, sizeof(msg));
}

static void midi_send_note(uint8_t channel, uint8_t note, uint8_t velocity, bool on)
{
    const uint8_t msg[3] = {(uint8_t)((on ? NOTE_ON : NOTE_OFF) | (channel & 0x0F)), note, on ? velocity : 0};
    midi_write_both(msg, sizeof(msg));
}

static void midi_send_pitch_bend(uint8_t channel, int16_t bend)
{
    const int32_t centered = 8192 + (int32_t)bend;
    const uint16_t value = (uint16_t)((centered < 0) ? 0 : (centered > 16383 ? 16383 : centered));
    const uint8_t msg[3] = {
        (uint8_t)(0xE0 | (channel & 0x0F)),
        (uint8_t)(value & 0x7F),
        (uint8_t)((value >> 7) & 0x7F),
    };
    midi_write_both(msg, sizeof(msg));
}

static void midi_note_all_notes_off(uint8_t channel)
{
    midi_send_cc(channel, 123, 0);
    midi_send_cc(channel, 120, 0);
}

static void midi_send_channel_state(uint8_t channel)
{
    const midi_channel_state_t *st = &s_channels[channel];
    midi_send_program(channel, st->program);
    midi_send_cc(channel, 7, st->volume);
    midi_send_cc(channel, 11, clamp_u8((int)st->expression * s_ui.master_volume / 127));
    midi_send_cc(channel, 10, st->pan);
    midi_send_cc(channel, 91, st->reverb);
    midi_send_cc(channel, 93, st->chorus);
    midi_send_cc(channel, 1, st->vibrato);
    midi_send_cc(channel, 64, st->sustain);
    midi_send_pitch_bend(channel, st->pitch_bend);
}

static void midi_sync_all_channels(void)
{
    for (uint8_t ch = 0; ch < 16; ch++) {
        midi_send_channel_state(ch);
    }
}

static void midi_adjust_master_volume(int delta)
{
    int v = (int)s_ui.master_volume + delta;
    s_ui.master_volume = clamp_u8(v);
    for (uint8_t ch = 0; ch < 16; ch++) {
        midi_send_channel_state(ch);
    }
}

static void midi_adjust_channel_volume(uint8_t ch, int delta)
{
    int v = (int)s_channels[ch].volume + delta;
    s_channels[ch].volume = clamp_u8(v);
    midi_send_cc(ch, 7, s_channels[ch].volume);
}

static void midi_adjust_channel_expression(uint8_t ch, int delta)
{
    int v = (int)s_channels[ch].expression + delta;
    s_channels[ch].expression = clamp_u8(v);
    midi_send_channel_state(ch);
}

static void midi_adjust_channel_program(uint8_t ch, int delta)
{
    int v = (int)s_channels[ch].program + delta;
    s_channels[ch].program = clamp_u8(v);
    midi_send_program(ch, s_channels[ch].program);
}

static void midi_adjust_channel_pan(uint8_t ch, int delta)
{
    int v = (int)s_channels[ch].pan + delta;
    s_channels[ch].pan = clamp_u8(v);
    midi_send_cc(ch, 10, s_channels[ch].pan);
}

static void midi_adjust_pitch_bend(uint8_t ch, int delta)
{
    int v = (int)s_channels[ch].pitch_bend + delta;
    if (v < -8192) {
        v = -8192;
    } else if (v > 8191) {
        v = 8191;
    }
    s_channels[ch].pitch_bend = (int16_t)v;
    midi_send_pitch_bend(ch, s_channels[ch].pitch_bend);
}

static void midi_adjust_channel_effect(uint8_t ch, uint8_t cc, int delta, uint8_t *field)
{
    int v = (int)(*field) + delta;
    *field = clamp_u8(v);
    midi_send_cc(ch, cc, *field);
}

static void midi_adjust_custom_cc_num(int delta)
{
    int v = (int)s_ui.custom_cc_num + delta;
    s_ui.custom_cc_num = clamp_u8(v);
}

static void midi_adjust_custom_cc_value(uint8_t ch, int delta)
{
    int v = (int)s_ui.custom_cc_value + delta;
    s_ui.custom_cc_value = clamp_u8(v);
    midi_send_cc(ch, s_ui.custom_cc_num, s_ui.custom_cc_value);
}

static void midi_toggle_mute(uint8_t ch)
{
    s_channels[ch].mute = !s_channels[ch].mute;
    if (s_channels[ch].mute) {
        midi_note_all_notes_off(ch);
        s_channels[ch].active_notes = 0;
    }
}

static void midi_toggle_solo(uint8_t ch)
{
    s_channels[ch].solo = !s_channels[ch].solo;
    if (!s_channels[ch].solo) {
        return;
    }
    for (uint8_t i = 0; i < 16; i++) {
        if (i != ch) {
            midi_note_all_notes_off(i);
            s_channels[i].active_notes = 0;
        }
    }
}

static void midi_panic_all(void)
{
    for (uint8_t ch = 0; ch < 16; ch++) {
        s_channels[ch].active_notes = 0;
        midi_note_all_notes_off(ch);
    }
}

static int midi_note_for_key(int row, int col, bool shift_held)
{
    static const int8_t note_map[KEY_COUNT] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        -1, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, -1, -1, -1,
        -1, -1, 70, 71, 72, 73, 74, 75, 76, 77, 78, -1, -1, -1,
        -1, -1, -1, 79, 80, 81, 82, 83, 84, 85, -1, -1, -1, -1,
    };
    const int idx = key_index(row, col);
    int note = note_map[idx];
    if (note < 0) {
        return -1;
    }
    if (shift_held) {
        note += 12;
    }
    note += s_ui.transpose + (s_ui.octave * 12);
    if (note < 0 || note > 127) {
        return -1;
    }
    return note;
}

static void midi_handle_play_press(int row, int col, bool shift_held)
{
    const int note = midi_note_for_key(row, col, shift_held);
    if (note < 0) {
        return;
    }
    const uint8_t ch = s_ui.selected_channel;
    if (!channel_audible(ch)) {
        return;
    }
    const uint8_t idx = (uint8_t)key_index(row, col);
    s_key_note[idx] = (uint8_t)note;
    s_key_channel[idx] = ch;
    const uint8_t velocity = clamp_u8((int)s_ui.velocity * s_ui.master_volume / 127);
    midi_send_note(ch, (uint8_t)note, velocity, true);
    s_channels[ch].active_notes++;
    status_record_tx_note((uint8_t)note);
}

static void midi_handle_play_release(int row, int col)
{
    const uint8_t idx = (uint8_t)key_index(row, col);
    if (s_key_note[idx] == 0xFF) {
        return;
    }
    const uint8_t ch = s_key_channel[idx];
    midi_send_note(ch, s_key_note[idx], 0, false);
    if (s_channels[ch].active_notes > 0) {
        s_channels[ch].active_notes--;
    }
    s_key_note[idx] = 0xFF;
    s_key_channel[idx] = 0;
}

static bool key_is(const key_label_t *k, const char *name)
{
    return strcmp(k->base, name) == 0;
}

static void midi_handle_control_press(int row, int col, bool shift_held)
{
    (void)shift_held;
    const key_label_t *k = key_at(row, col);
    if (key_is(k, "Tab")) {
        s_ui.view_page = (s_ui.view_page + 1) & 0x03;
        return;
    }
    if (key_is(k, "Ctrl")) {
        midi_panic_all();
        return;
    }
    if (key_is(k, "Space")) {
        s_channels[s_ui.selected_channel].sustain = s_channels[s_ui.selected_channel].sustain ? 0 : 127;
        midi_send_cc(s_ui.selected_channel, 64, s_channels[s_ui.selected_channel].sustain);
        return;
    }
    if (row == 2 && col == 0) { // Fn
        return;
    }
    if (row == 2 && col == 1) { // Shift
        return;
    }

    const uint8_t ch = s_ui.selected_channel;
    if (row == 1) {
        switch (col) {
        case 1: s_ui.selected_channel = (s_ui.selected_channel + 15) & 0x0F; midi_send_channel_state(s_ui.selected_channel); return; // q
        case 2: s_ui.selected_channel = (s_ui.selected_channel + 1) & 0x0F; midi_send_channel_state(s_ui.selected_channel); return; // w
        case 3: midi_adjust_master_volume(-4); return; // e
        case 4: midi_adjust_master_volume(+4); return; // r
        case 5: midi_adjust_channel_volume(ch, -4); return; // t
        case 6: midi_adjust_channel_volume(ch, +4); return; // y
        case 7: midi_adjust_channel_expression(ch, -4); return; // u
        case 8: midi_adjust_channel_expression(ch, +4); return; // i
        case 9: midi_adjust_channel_program(ch, -1); return; // o
        case 10: midi_adjust_channel_program(ch, +1); return; // p
        case 11: midi_adjust_pitch_bend(ch, -256); return; // [
        case 12: midi_adjust_pitch_bend(ch, +256); return; // ]
        default:
            break;
        }
    } else if (row == 0) {
        switch (col) {
        case 1: midi_adjust_custom_cc_num(-1); return; // 1
        case 2: midi_adjust_custom_cc_num(+1); return; // 2
        case 3: midi_adjust_custom_cc_value(ch, -4); return; // 3
        case 4: midi_adjust_custom_cc_value(ch, +4); return; // 4
        case 13: midi_note_all_notes_off(ch); s_channels[ch].active_notes = 0; return; // Backspace
        default:
            break;
        }
    } else if (row == 2) {
        switch (col) {
        case 2: midi_adjust_channel_pan(ch, -4); return; // a
        case 3: midi_adjust_channel_pan(ch, +4); return; // s
        case 4: midi_adjust_channel_effect(ch, 91, -4, &s_channels[ch].reverb); return; // d
        case 5: midi_adjust_channel_effect(ch, 91, +4, &s_channels[ch].reverb); return; // f
        case 6: midi_adjust_channel_effect(ch, 93, -4, &s_channels[ch].chorus); return; // g
        case 7: midi_adjust_channel_effect(ch, 93, +4, &s_channels[ch].chorus); return; // h
        case 8: midi_adjust_channel_effect(ch, 1, -4, &s_channels[ch].vibrato); return; // j
        case 9: midi_adjust_channel_effect(ch, 1, +4, &s_channels[ch].vibrato); return; // k
        case 10: midi_toggle_mute(ch); return; // l
        case 11: midi_toggle_solo(ch); return; // ;
        case 12: s_channels[ch].sustain = s_channels[ch].sustain ? 0 : 127; midi_send_cc(ch, 64, s_channels[ch].sustain); return; // '
        case 13: midi_send_channel_state(ch); return; // Enter
        default:
            break;
        }
    } else if (row == 3) {
        switch (col) {
        case 3: s_ui.transpose -= 1; return; // z
        case 4: s_ui.transpose += 1; return; // x
        case 5: s_ui.octave -= 1; return; // c
        case 6: s_ui.octave += 1; return; // v
        case 7: s_ui.velocity = clamp_u8((int)s_ui.velocity - 4); return; // b
        case 8: s_ui.velocity = clamp_u8((int)s_ui.velocity + 4); return; // n
        case 9: midi_note_all_notes_off(ch); return; // m
        case 10: midi_panic_all(); return; // ,
        case 11: s_ui.view_page = (s_ui.view_page + 3) & 0x03; return; // .
        case 12: s_ui.view_page = (s_ui.view_page + 1) & 0x03; return; // /
        default:
            break;
        }
    }
}

static void midi_render_status_screen(void)
{
    char line_title[32];
    char line_summary[48];
    char line_detail[48];
    char line_page[32];
    char line_ch[4][40];
    const uint8_t page_base = (s_ui.view_page & 0x03) * 4;

    const midi_channel_state_t *sel = &s_channels[s_ui.selected_channel];
    snprintf(line_title, sizeof(line_title), "MIDI PERFORMANCE");
    snprintf(line_summary, sizeof(line_summary), "CH%02u PG%03u MV%03u VL%03u", s_ui.selected_channel,
             sel->program, s_ui.master_volume, s_ui.velocity);
    snprintf(line_detail, sizeof(line_detail), "PA%03u RV%03u CH%03u VB%03u PB%+04d", sel->pan, sel->reverb, sel->chorus,
             sel->vibrato, sel->pitch_bend);
    snprintf(line_page, sizeof(line_page), "PAGE%u OCT%+d TR%+d", s_ui.view_page, s_ui.octave, s_ui.transpose);

    fb_clear(COLOR_BLACK);
    fb_draw_text(6, 4, line_title, COLOR_WHITE, 2);
    fb_draw_text(6, 22, line_summary, COLOR_GREEN, 1);
    fb_draw_text(6, 34, line_detail, COLOR_WHITE, 1);
    fb_draw_text(6, 46, line_page, COLOR_WHITE, 1);
    snprintf(line_page, sizeof(line_page), "CC%03u=%03u", s_ui.custom_cc_num, s_ui.custom_cc_value);
    fb_draw_text(126, 46, line_page, COLOR_GREEN, 1);

    for (uint8_t i = 0; i < 4; i++) {
        const uint8_t ch = page_base + i;
        const midi_channel_state_t *st = &s_channels[ch];
        snprintf(line_ch[i], sizeof(line_ch[i]), "%cCH%02u P%03u V%03u E%03u N%02u %c%c",
                 ch == s_ui.selected_channel ? '>' : ' ',
                 ch, st->program, st->volume, st->expression, st->active_notes,
                 st->mute ? 'M' : '-', st->solo ? 'S' : '-');
        fb_draw_text(6, 60 + (i * 18), line_ch[i], ch == s_ui.selected_channel ? COLOR_GREEN : COLOR_WHITE, 1);
    }

    fb_draw_text(6, 122, "FN 1/2 CC# 3/4 CCV Q/W CH E/R MSTR", COLOR_RED, 1);
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(s_lcd_panel, 0, 0, LCD_WIDTH, LCD_HEIGHT, s_framebuffer));
}

static void midi_keyboard_scan_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint64_t new_pressed = 0;
        for (uint8_t i = 0; i < 8; i++) {
            keyboard_set_row(i);
            esp_rom_delay_us(5);
            for (uint8_t j = 0; j < 7; j++) {
                if (gpio_get_level(s_keyboard_cols[j]) == 0) {
                    const int y_scan = (i > 3) ? (i - 4) : i;
                    const int y_phys = 3 - y_scan;
                    const int x_phys = (i > 3) ? (j * 2) : (j * 2 + 1);
                    new_pressed |= ((uint64_t)1 << key_index(y_phys, x_phys));
                }
            }
        }

        const bool fn_held = key_is_down(new_pressed, KEY_FN_ROW, KEY_FN_COL);
        const bool shift_held = key_is_down(new_pressed, KEY_SHIFT_ROW, KEY_SHIFT_COL);
        const uint64_t newly_pressed = new_pressed & ~s_prev_key_mask;
        const uint64_t newly_released = s_prev_key_mask & ~new_pressed;

        for (int row = 0; row < KEY_ROW_COUNT; row++) {
            for (int col = 0; col < KEY_COL_COUNT; col++) {
                const uint64_t bit = ((uint64_t)1 << key_index(row, col));
                if (newly_pressed & bit) {
                    const key_label_t *k = key_at(row, col);
                    if (fn_held) {
                        midi_handle_control_press(row, col, shift_held);
                    } else if (key_is_letter_label(k->base)) {
                        midi_handle_play_press(row, col, shift_held);
                    } else if (key_is(k, "Tab")) {
                        s_ui.view_page = (s_ui.view_page + (shift_held ? 3 : 1)) & 0x03;
                    } else if (key_is(k, "Ctrl")) {
                        midi_panic_all();
                    }
                }
                if (newly_released & bit) {
                    const key_label_t *k = key_at(row, col);
                    if (!fn_held && key_is_letter_label(k->base)) {
                        midi_handle_play_release(row, col);
                    }
                }
            }
        }

        s_prev_key_mask = new_pressed;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static bool midi_channel_note_allowed(uint8_t status, uint8_t velocity)
{
    if ((status & 0xF0) != NOTE_ON) {
        return true;
    }
    if (velocity == 0) {
        return true;
    }
    return channel_audible(status & 0x0F);
}

static void midi_apply_inbound_channel_state(uint8_t status, uint8_t data1, uint8_t data2)
{
    const uint8_t ch = status & 0x0F;
    switch (status & 0xF0) {
    case 0x80:
    case 0x90:
        if ((status & 0xF0) == NOTE_ON && data2 > 0) {
            s_channels[ch].active_notes++;
        } else if (s_channels[ch].active_notes > 0) {
            s_channels[ch].active_notes--;
        }
        break;
    case 0xB0:
        switch (data1) {
        case 7:
            s_channels[ch].volume = data2;
            break;
        case 10:
            s_channels[ch].pan = data2;
            break;
        case 11:
            s_channels[ch].expression = data2;
            break;
        case 1:
            s_channels[ch].vibrato = data2;
            break;
        case 64:
            s_channels[ch].sustain = data2;
            break;
        case 91:
            s_channels[ch].reverb = data2;
            break;
        case 93:
            s_channels[ch].chorus = data2;
            break;
        default:
            break;
        }
        break;
    case 0xC0:
        s_channels[ch].program = data1;
        break;
    case 0xE0:
        s_channels[ch].pitch_bend = (int16_t)(((int)data2 << 7) | data1) - 8192;
        break;
    default:
        break;
    }
}

static size_t usb_midi_packet_data_len(uint8_t cin)
{
    switch (cin & 0x0F) {
    case 0x5:
    case 0xF:
        return 1;
    case 0x2:
    case 0x6:
    case 0xC:
    case 0xD:
        return 2;
    default:
        return 3;
    }
}

static int midi_status_data_len(uint8_t status)
{
    if ((status & 0xF0) >= 0x80 && (status & 0xF0) <= 0xE0) {
        if ((status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0) {
            return 1;
        }
        return 2;
    }
    switch (status) {
    case 0xF1:
    case 0xF3:
        return 1;
    case 0xF2:
        return 2;
    default:
        return 0;
    }
}

static const uint8_t *glyph_for_char(char c)
{
    static const uint8_t glyph_space[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
    static const uint8_t glyph_dash[5] = {0x08, 0x08, 0x08, 0x08, 0x08};
    static const uint8_t glyph_colon[5] = {0x00, 0x36, 0x36, 0x00, 0x00};
    static const uint8_t glyph_0[5] = {0x3E, 0x51, 0x49, 0x45, 0x3E};
    static const uint8_t glyph_1[5] = {0x00, 0x42, 0x7F, 0x40, 0x00};
    static const uint8_t glyph_2[5] = {0x42, 0x61, 0x51, 0x49, 0x46};
    static const uint8_t glyph_3[5] = {0x21, 0x41, 0x45, 0x4B, 0x31};
    static const uint8_t glyph_4[5] = {0x18, 0x14, 0x12, 0x7F, 0x10};
    static const uint8_t glyph_5[5] = {0x27, 0x45, 0x45, 0x45, 0x39};
    static const uint8_t glyph_6[5] = {0x3C, 0x4A, 0x49, 0x49, 0x30};
    static const uint8_t glyph_7[5] = {0x01, 0x71, 0x09, 0x05, 0x03};
    static const uint8_t glyph_8[5] = {0x36, 0x49, 0x49, 0x49, 0x36};
    static const uint8_t glyph_9[5] = {0x06, 0x49, 0x49, 0x29, 0x1E};
    static const uint8_t glyph_A[5] = {0x7E, 0x11, 0x11, 0x11, 0x7E};
    static const uint8_t glyph_B[5] = {0x7F, 0x49, 0x49, 0x49, 0x36};
    static const uint8_t glyph_C[5] = {0x3E, 0x41, 0x41, 0x41, 0x22};
    static const uint8_t glyph_D[5] = {0x7F, 0x41, 0x41, 0x22, 0x1C};
    static const uint8_t glyph_E[5] = {0x7F, 0x49, 0x49, 0x49, 0x41};
    static const uint8_t glyph_H[5] = {0x7F, 0x08, 0x08, 0x08, 0x7F};
    static const uint8_t glyph_I[5] = {0x00, 0x41, 0x7F, 0x41, 0x00};
    static const uint8_t glyph_K[5] = {0x7F, 0x08, 0x14, 0x22, 0x41};
    static const uint8_t glyph_L[5] = {0x7F, 0x40, 0x40, 0x40, 0x40};
    static const uint8_t glyph_M[5] = {0x7F, 0x02, 0x04, 0x02, 0x7F};
    static const uint8_t glyph_N[5] = {0x7F, 0x04, 0x08, 0x10, 0x7F};
    static const uint8_t glyph_O[5] = {0x3E, 0x41, 0x41, 0x41, 0x3E};
    static const uint8_t glyph_R[5] = {0x7F, 0x09, 0x19, 0x29, 0x46};
    static const uint8_t glyph_S[5] = {0x46, 0x49, 0x49, 0x49, 0x31};
    static const uint8_t glyph_T[5] = {0x01, 0x01, 0x7F, 0x01, 0x01};
    static const uint8_t glyph_U[5] = {0x3F, 0x40, 0x40, 0x40, 0x3F};
    static const uint8_t glyph_X[5] = {0x63, 0x14, 0x08, 0x14, 0x63};
    static const uint8_t glyph_Y[5] = {0x03, 0x04, 0x78, 0x04, 0x03};

    switch (c) {
    case ' ':
        return glyph_space;
    case '-':
        return glyph_dash;
    case ':':
        return glyph_colon;
    case '0':
        return glyph_0;
    case '1':
        return glyph_1;
    case '2':
        return glyph_2;
    case '3':
        return glyph_3;
    case '4':
        return glyph_4;
    case '5':
        return glyph_5;
    case '6':
        return glyph_6;
    case '7':
        return glyph_7;
    case '8':
        return glyph_8;
    case '9':
        return glyph_9;
    case 'A':
        return glyph_A;
    case 'B':
        return glyph_B;
    case 'C':
        return glyph_C;
    case 'D':
        return glyph_D;
    case 'E':
        return glyph_E;
    case 'H':
        return glyph_H;
    case 'I':
        return glyph_I;
    case 'K':
        return glyph_K;
    case 'L':
        return glyph_L;
    case 'M':
        return glyph_M;
    case 'N':
        return glyph_N;
    case 'O':
        return glyph_O;
    case 'R':
        return glyph_R;
    case 'S':
        return glyph_S;
    case 'T':
        return glyph_T;
    case 'U':
        return glyph_U;
    case 'X':
        return glyph_X;
    case 'Y':
        return glyph_Y;
    default:
        return glyph_space;
    }
}

static void fb_clear(uint16_t color)
{
    for (size_t i = 0; i < LCD_WIDTH * LCD_HEIGHT; ++i) {
        s_framebuffer[i] = color;
    }
}

static void fb_draw_char(int x, int y, char c, uint16_t color, uint8_t scale)
{
    const uint8_t *glyph = glyph_for_char(c);
    for (int gx = 0; gx < 5; gx++) {
        uint8_t line = glyph[gx];
        for (int gy = 0; gy < 7; gy++) {
            if (!(line & (1U << gy))) {
                continue;
            }
            for (int sx = 0; sx < scale; sx++) {
                for (int sy = 0; sy < scale; sy++) {
                    int px = x + (gx * scale) + sx;
                    int py = y + (gy * scale) + sy;
                    if (px >= 0 && px < LCD_WIDTH && py >= 0 && py < LCD_HEIGHT) {
                        s_framebuffer[(py * LCD_WIDTH) + px] = color;
                    }
                }
            }
        }
    }
}

static void fb_draw_text(int x, int y, const char *text, uint16_t color, uint8_t scale)
{
    while (*text) {
        fb_draw_char(x, y, *text, color, scale);
        x += (6 * scale);
        text++;
    }
}

static void keyboard_set_row(uint8_t row)
{
    gpio_set_level(PIN_KBD_A0, row & 0x01);
    gpio_set_level(PIN_KBD_A1, (row >> 1) & 0x01);
    gpio_set_level(PIN_KBD_A2, (row >> 2) & 0x01);
}

static void keyboard_scan_task(void *arg)
{
    midi_keyboard_scan_task(arg);
}

static void midi_synth_uart_init(void)
{
    const uart_config_t uart_cfg = {
        .baud_rate = MIDI_SYNTH_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_ERROR_CHECK(uart_driver_install(MIDI_SYNTH_UART, MIDI_SYNTH_RX_BUF_LEN, MIDI_SYNTH_TX_BUF_LEN, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(MIDI_SYNTH_UART, &uart_cfg));
    ESP_ERROR_CHECK(uart_set_pin(MIDI_SYNTH_UART, PIN_PORTA_TX, PIN_PORTA_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

static void status_display_task(void *arg)
{
    (void)arg;
    for (;;) {
        status_set_usb_mounted(tud_midi_mounted());
        midi_render_status_screen();
        vTaskDelay(pdMS_TO_TICKS(120));
    }
}

static void keyboard_init(void)
{
    const gpio_config_t sel_cfg = {
        .pin_bit_mask = (1ULL << PIN_KBD_A0) | (1ULL << PIN_KBD_A1) | (1ULL << PIN_KBD_A2),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&sel_cfg));

    uint64_t col_mask = 0;
    for (size_t i = 0; i < sizeof(s_keyboard_cols) / sizeof(s_keyboard_cols[0]); i++) {
        col_mask |= (1ULL << s_keyboard_cols[i]);
    }
    const gpio_config_t col_cfg = {
        .pin_bit_mask = col_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&col_cfg));

    keyboard_set_row(0);
}

static void display_init(void)
{
    const gpio_config_t bl_cfg = {
        .pin_bit_mask = (1ULL << PIN_LCD_BL),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&bl_cfg));
    ESP_ERROR_CHECK(gpio_set_level(PIN_LCD_BL, 1));

    const spi_bus_config_t bus_cfg = {
        .sclk_io_num = PIN_LCD_SCLK,
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_WIDTH * 20 * (LCD_BPP / 8),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io_handle = NULL;
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = PIN_LCD_CS,
        .dc_gpio_num = PIN_LCD_DC,
        .spi_mode = 0,
        .pclk_hz = 40 * 1000 * 1000,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_cfg, &io_handle));

    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = PIN_LCD_RST,
        .bits_per_pixel = LCD_BPP,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_cfg, &s_lcd_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_lcd_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_lcd_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(s_lcd_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(s_lcd_panel, true, false));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_lcd_panel, 40, 52));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_lcd_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_lcd_panel, true));
}

static void midi_bridge_usb_to_porta_task(void *arg)
{
    (void)arg;
    uint8_t packet[4];
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1));
        while (tud_midi_available()) {
            if (tud_midi_packet_read(packet)) {
                const size_t payload_len = usb_midi_packet_data_len(packet[0]);
                const uint8_t status = packet[1];
                if (!midi_channel_note_allowed(status, packet[3])) {
                    continue;
                }
                midi_apply_inbound_channel_state(status, packet[2], packet[3]);
                midi_porta_write(&packet[1], payload_len);
                if (((status & 0xF0) == NOTE_ON) && packet[3] > 0) {
                    status_record_rx_note(packet[2]);
                }
            }
        }
    }
}

static void midi_bridge_porta_to_usb_task(void *arg)
{
    (void)arg;
    uint8_t byte = 0;
    uint8_t msg[3] = {0};
    uint8_t running_status = 0;
    int expected_data_len = 0;
    int data_pos = 0;

    for (;;) {
        const int n = uart_read_bytes(MIDI_SYNTH_UART, &byte, 1, pdMS_TO_TICKS(10));
        if (n <= 0) {
            continue;
        }

        if (byte >= 0xF8) {
            midi_usb_write(&byte, 1);
            continue;
        }

        if (byte & 0x80) {
            running_status = byte;
            expected_data_len = midi_status_data_len(byte);
            data_pos = 0;
            msg[0] = byte;
            if (expected_data_len == 0) {
                midi_usb_write(&byte, 1);
                running_status = 0;
            }
            continue;
        }

        if (running_status == 0 || expected_data_len <= 0) {
            continue;
        }

        msg[1 + data_pos] = byte;
        data_pos++;

        if (data_pos >= expected_data_len) {
            const size_t msg_len = (size_t)(1 + expected_data_len);
            if (!midi_channel_note_allowed(msg[0], msg_len > 2 ? msg[2] : 0)) {
                data_pos = 0;
                if (running_status >= 0xF0) {
                    running_status = 0;
                    expected_data_len = 0;
                }
                continue;
            }
            midi_apply_inbound_channel_state(msg[0], msg[1], msg_len > 2 ? msg[2] : 0);
            midi_usb_write(msg, msg_len);
            if ((msg[0] & 0xF0) == NOTE_ON && expected_data_len >= 2 && msg[2] > 0) {
                status_record_tx_note(msg[1]);
            }
            data_pos = 0;
            if (running_status >= 0xF0) {
                running_status = 0;
                expected_data_len = 0;
            }
            msg[0] = running_status;
        }
    }
}

void app_main(void)
{
    for (uint8_t ch = 0; ch < 16; ch++) {
        s_channels[ch].program = 0;
        s_channels[ch].volume = 100;
        s_channels[ch].expression = 127;
        s_channels[ch].pan = 64;
        s_channels[ch].reverb = 32;
        s_channels[ch].chorus = 0;
        s_channels[ch].vibrato = 0;
        s_channels[ch].sustain = 0;
        s_channels[ch].mute = false;
        s_channels[ch].solo = false;
        s_channels[ch].active_notes = 0;
        s_channels[ch].pitch_bend = 0;
    }
    for (size_t i = 0; i < KEY_COUNT; i++) {
        s_key_note[i] = 0xFF;
        s_key_channel[i] = 0;
    }

    display_init();
    keyboard_init();
    midi_synth_uart_init();
    xTaskCreate(status_display_task, "status_display_task", 6 * 1024, NULL, 4, NULL);
    xTaskCreate(keyboard_scan_task, "keyboard_scan_task", 3 * 1024, NULL, 4, NULL);

    ESP_LOGI(TAG, "USB initialization");

    tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();

    tusb_cfg.descriptor.string = s_str_desc;
    tusb_cfg.descriptor.string_count = sizeof(s_str_desc) / sizeof(s_str_desc[0]);
    tusb_cfg.descriptor.full_speed_config = s_midi_cfg_desc;
#if (TUD_OPT_HIGH_SPEED)
    tusb_cfg.descriptor.high_speed_config = s_midi_hs_cfg_desc;
    tusb_cfg.descriptor.qualifier = NULL;
#endif // TUD_OPT_HIGH_SPEED

    ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));
    status_set_usb_mounted(tud_midi_mounted());
    midi_sync_all_channels();

    ESP_LOGI(TAG, "USB initialization DONE");

    ESP_LOGI(TAG, "MIDI bridge task init");
    xTaskCreate(midi_bridge_usb_to_porta_task, "midi_bridge_usb_to_porta_task", 4 * 1024, NULL, 5, NULL);
    xTaskCreate(midi_bridge_porta_to_usb_task, "midi_bridge_porta_to_usb_task", 4 * 1024, NULL, 5, NULL);
}
