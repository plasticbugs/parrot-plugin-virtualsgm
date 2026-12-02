// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// screen.h -- the plugin's own screens (the game list, messages), drawn on
// the machine's video chip in its text mode: 40 columns of the SDK's 6x8
// font (cvfont.h), 24 rows, so the same mirror (lib/tms9918) that sends a
// game's picture to the console sends these too. Two colours for the
// whole screen; a row is picked out in inverse.
#pragma once
#include <stdbool.h>

#include "tms9918/tms.h"

#define SCR_COLS 40
#define SCR_ROWS 24

// text mode, the font (and an inverse copy), every row blank
void scr_start(tms_t *t);
// row's text from col on, cut or padded with spaces to width columns
void scr_text(int row, int col, int width, const char *s, bool inverse);
void scr_clear(void);
// the rows into the chip's name table, where they changed
void scr_show(tms_t *t);
