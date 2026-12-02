// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// screen.c -- the plugin's text screens (screen.h).
#include "screen.h"

#include <string.h>

#include "cvfont.h"

#define NAMES    0x1800                 // R2 6: the 960 names
#define PATTERNS 0x0000                 // R4 0: characters 32-126, and 160-254 in inverse
#define COLOURS  0xF4                   // R7: white on dark blue

static uint8_t rows[SCR_ROWS][SCR_COLS];
static uint8_t shown[SCR_ROWS][SCR_COLS];

static void set_addr(tms_t *t, uint16_t a) {
    tms_write_ctrl(t, (uint8_t)a);
    tms_write_ctrl(t, (uint8_t)(0x40 | (a >> 8)));
}

static void set_reg(tms_t *t, int r, uint8_t v) {
    tms_write_ctrl(t, v);
    tms_write_ctrl(t, (uint8_t)(0x80 | r));
}

void scr_start(tms_t *t) {
    set_reg(t, 1, 0x80);                // 16K, the screen off while it's filled
    set_reg(t, 0, 0x00);
    set_reg(t, 2, NAMES >> 10);
    set_reg(t, 3, 0x00);
    set_reg(t, 4, PATTERNS >> 11);
    set_reg(t, 5, 0x36);
    set_reg(t, 6, 0x07);
    set_reg(t, 7, COLOURS);
    set_addr(t, PATTERNS);
    for (int ch = 0; ch < 256; ch++) {
        const int c = ch & 0x7F;
        for (int r = 0; r < 8; r++) {
            uint8_t bits = c >= 32 && c < 127 ? cvfont[c - 32][r] : 0;
            if (ch & 0x80) bits = (uint8_t)~bits;
            tms_write_data(t, bits);
        }
    }
    scr_clear();
    memset(shown, 0xFF, sizeof shown);
    scr_show(t);
    set_reg(t, 1, 0xD0);                // 16K, the screen on, text mode
}

void scr_clear(void) { memset(rows, ' ', sizeof rows); }

void scr_text(int row, int col, int width, const char *s, bool inverse) {
    if (row < 0 || row >= SCR_ROWS) return;
    for (int i = 0; i < width && col + i < SCR_COLS; i++) {
        if (col + i < 0) continue;
        char c = s && *s ? *s++ : ' ';
        if (c < 32 || c > 126) c = '?';
        rows[row][col + i] = (uint8_t)(inverse ? c | 0x80 : c);
    }
}

void scr_show(tms_t *t) {
    for (int r = 0; r < SCR_ROWS; r++) {
        if (!memcmp(rows[r], shown[r], SCR_COLS)) continue;
        set_addr(t, (uint16_t)(NAMES + r * SCR_COLS));
        for (int c = 0; c < SCR_COLS; c++) tms_write_data(t, rows[r][c]);
        memcpy(shown[r], rows[r], SCR_COLS);
    }
}
