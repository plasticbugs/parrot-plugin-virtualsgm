// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// pcm.c -- pcm.h, as the ADAM plugin's (the same rule and the same gain).
// The level is the sum of the voices that sit on a steady output: an
// SN76489 tone with a period of 0 or 1, an AY voice with its tone and noise
// off in the mixer. Each sample is the level's mean over its time,
// ARC_PCM_N of them to a frame of the machine's, so the console's
// back-to-back lists take them as fast as they come (the machine runs a
// frame a list, 0.6% below its own speed, while they play). The level's
// average is taken out.
#include "pcm.h"

#include <string.h>

#include "cv.h"
#include "arcade/arclist.h"

#define SAMPLE_T  (CV_FRAME * 16 / ARC_PCM_N)  // a sample's time, in 1/16ths of a cycle
#define BUSY_WRITES 60              // volume writes in a frame: samples, not tones
#define BUSY_FRAMES 20              // frames samples go on after the last such frame
#define RING 1024u
// the level (0 to 3 x 4096) to the samples, x 256: x 4, as the ADAM plugin
// has it (0.1.2) for the same kind of samples through the Super Game
// Module's AY, as loud as the console's DAC plays them cleanly.
#ifndef GAIN_Q8
#define GAIN_Q8 1024
#endif

// the voices' levels, x 4096 (MAME's SN76489: 2 dB a step; the AY's table)
static const uint16_t sn_level[16] = {4096, 3254, 2584, 2053, 1631, 1295, 1029, 817,
                                      649, 516, 410, 325, 258, 205, 163, 0};
static const uint16_t ay_level[16] = {0, 43, 61, 91, 131, 191, 272, 425,
                                      498, 841, 1198, 1529, 2018, 2603, 3300, 4096};

static uint32_t sn_lvl, ay_lvl;     // each chip's part of the level
static uint64_t at16;               // where the samples have got to, in 1/16ths of a cycle
static uint64_t acc;                // the level x time in the sample being made
static uint32_t writes;             // volume writes this frame
static uint32_t busy;               // frames of samples to go
static int32_t dc;                  // the level's average, x 256
static int16_t ring[RING];
static uint32_t head, tail;

void pcm_reset(void) {
    sn_lvl = ay_lvl = 0;
    at16 = (uint64_t)cv_now() * 16;
    acc = 0;
    writes = busy = 0;
    dc = 0;
    head = tail = 0;
}

// the level held from where the samples are to t
static void run_to(uint64_t t) {
    const uint64_t t16 = t * 16;
    const uint32_t level = sn_lvl + ay_lvl;
    while (t16 > at16) {
        const uint64_t edge = at16 - at16 % SAMPLE_T + SAMPLE_T;
        const uint64_t to = t16 < edge ? t16 : edge;
        acc += (uint64_t)level * (to - at16);
        at16 = to;
        if (at16 == edge) {
            const int32_t x = (int32_t)(acc / SAMPLE_T);
            acc = 0;
            dc += (x * 256 - dc) / 512;             // the average, over about 0.09 s
            int32_t y = (x - dc / 256) * GAIN_Q8 / 256;
            y = y > 32767 ? 32767 : y < -32768 ? -32768 : y;
            if (head - tail >= RING) tail++;
            ring[head++ % RING] = (int16_t)y;
        }
    }
}

void pcm_sn(uint64_t t, const ay2sn_sn_t *sn) {
    run_to(t);
    uint32_t l = 0;
    for (int v = 0; v < 3; v++)
        if (sn->reg[v * 2] <= 1) l += sn_level[sn->reg[v * 2 + 1] & 15];
    if (l != sn_lvl) writes++;
    sn_lvl = l;
}

void pcm_ay(uint64_t t, const uint8_t ay[16]) {
    run_to(t);
    uint32_t l = 0;
    for (int v = 0; v < 3; v++)
        if ((ay[7] >> v & 9) == 9 && !(ay[8 + v] & 0x10)) l += ay_level[ay[8 + v] & 15];
    if (l != ay_lvl) writes++;
    ay_lvl = l;
}

#ifdef PCM_LOG
#include <stdio.h>
#endif

void pcm_frame(uint64_t end) {
    run_to(end);
#ifdef PCM_LOG
    if (writes) fprintf(stderr, "pcm: %.2f s %u level changes\n", (double)end / 3579545.0, writes);
#endif
    if (writes >= BUSY_WRITES) busy = BUSY_FRAMES;
    else if (busy) busy--;
    writes = 0;
    if (!busy) tail = head;                         // nothing kept for later
}

bool pcm_busy(void) { return busy != 0; }

void pcm_take(int16_t *s, int n) {
    for (int k = 0; k < n && tail != head; k++) {
        const int32_t v = s[k] + ring[tail++ % RING];
        s[k] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}
