// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// lists.c -- lists.h. A game that plays no samples gets the mirror's
// lists, as before samples came in (0.1.7), byte for byte.
#include "lists.h"

#include <string.h>

#include "arcade/arcdac.h"
#include "arcade/arclist.h"
#include "cv.h"
#include "pcm.h"

#ifndef LISTS_REFRESH_BYTES
#define LISTS_REFRESH_BYTES 64      // video RAM sent again in each list with samples: all 16K in 256 lists
#endif

static mirror_t mirror;
static arc_dac_t dac;
static bool b2b;                    // the last list had samples, back to back
static uint32_t fill_at;            // where the fill looks next
static uint32_t refresh_at;         // where the next bytes sent again start
static uint32_t refresh_left;       // of this list's LISTS_REFRESH_BYTES
static const uint8_t SILENCE[4] = {0x9F, 0xBF, 0xDF, 0xFF};

const mirror_t *lists_mirror(void) { return &mirror; }

void lists_init(void) {
    mirror_reset(&mirror);
    mirror.start_t = 660;           // the kernel reads controller 2 first (CONTROLLER2)
    arc_dac_init(&dac);
    b2b = false;
    fill_at = refresh_at = 0;
}

// Between a list's samples: first a few bytes of video RAM sent again, in
// turn, whatever else is going (a byte the console read wrong off the
// cart's bus is put right within about 4 seconds: while samples play the
// picture's changes can take all of every list, and the mirror's own lists,
// which send bytes again with the room they have left, don't come); then
// the video RAM bytes the console hasn't got yet; then (to fill the time)
// bytes it has, sent again. The blocks to look at are the mirror's pending
// ones, with the ones the machine wrote since added (lists_make), so the
// mirror goes on from here when the samples stop. A list with samples has
// no blank part, and a register can only be written in one, so the
// registers go in the mirror's own lists (lists_make).
static void fill_video(void *ctx, arc_list_t *l, uint32_t until) {
    (void)ctx;
    while (l->t + ARC_RUN_T + ARC_BYTE_T <= until) {
        uint32_t n = (until - l->t - ARC_RUN_T) / ARC_BYTE_T;
        if (n > 255) n = 255;
        uint32_t a;
        if (refresh_left) {
            a = refresh_at;
            if (n > refresh_left) n = refresh_left;
            if (a + n > 0x4000) n = 0x4000 - a;
            refresh_left -= n;
            refresh_at = (a + n) & 0x3FFF;
        } else {
            a = fill_at;
            for (uint32_t k = 0; k < 256; k++) {    // the next pending block that differs
                const uint32_t blk = ((fill_at >> 6) + k) & 255;
                if (!(mirror.pending[blk >> 5] >> (blk & 31) & 1)) continue;
                uint32_t x = blk << 6;
                const uint32_t end = x + 64;
                while (x < end && mirror.vram[x] == cv.vdp.vram[x]) x++;
                if (x < end) {
                    a = x;
                    break;
                }
                mirror.pending[blk >> 5] &= ~(1u << (blk & 31));
            }
            if (a + n > 0x4000) n = 0x4000 - a;
            fill_at = (a + n) & 0x3FFF;
        }
        arc_list_run_bytes(l, (uint16_t)a, cv.vdp.vram + a, (int)n);
        memcpy(mirror.vram + a, cv.vdp.vram + a, n);
    }
}

// A list with no samples while they play (the registers go in it): the
// DAC held at its middle, where a sample of 0 puts it, as a plain list's
// sound bytes. Silence would be a step down and up again, a pop.
static int dac_hold(uint8_t *psg) {
    if (!dac.on) return arc_dac_silence(&dac, psg);     // not started: it comes up with the samples
    static const int16_t zero = 0;
    const arc_pcm_t *p = arc_dac_samples(&dac, &zero, 1);
    memcpy(psg, p->s[ARC_PCM_N - 1], p->ns);
    memcpy(psg + p->ns, p->more, p->nmore);
    return p->ns + p->nmore;
}

size_t lists_make(uint8_t *list, bool running, bool sprite_turns) {
    uint8_t psg[AY2SN_OUT_MAX];
    int n;
    // Samples, but not while the console's registers aren't the machine's:
    // then the mirror's lists send them (and catch the picture up while the
    // console's screen is held off for it), and the samples of those lists
    // go unplayed. A game that plays samples all the time (a video through
    // the volumes) would otherwise never have its screen turned on.
    const bool samples = running && pcm_busy();
    if (samples && !mirror_regs_differ(&mirror, &cv.vdp)) {
        int16_t s[ARC_PCM_N];
        memset(s, 0, sizeof s);
        pcm_take(s, ARC_PCM_N);
        b2b = true;
        uint32_t written[8] = {0};
        tms_take_dirty(&cv.vdp, written);
        for (int i = 0; i < 8; i++) mirror.pending[i] |= written[i];
        if (mirror.sat_on) {        // the mirror's own sprite table: the machine's goes back
            mirror.pending[mirror.sat_base >> 11] |= 3u << (mirror.sat_base >> 6 & 31);
            mirror.sat_on = false;
        }
        refresh_left = LISTS_REFRESH_BYTES;
        return arc_pcm_list(list, arc_dac_samples(&dac, s, ARC_PCM_N), fill_video, NULL);
    }
    if (samples) {
        // This list's samples aren't played: they go, so the sound stays
        // with the picture (kept, they'd come a list late from now on)
        int16_t s[ARC_PCM_N];
        pcm_take(s, ARC_PCM_N);
        n = dac_hold(psg);
        if (b2b) {                  // the short list that ends the run (below), the DAC held
            b2b = false;
            arc_list_t l;
            arc_list_b2b(&l, list);
            arc_list_psg(&l, psg, n);
            return arc_list_end(&l);
        }
        mirror.sprite_turns = sprite_turns;
        return mirror_frame(&mirror, &cv.vdp, psg, n, list);
    }
    if (b2b) {
        // after samples, a short list with nothing in the blank: the next
        // starts with a frame again
        b2b = false;
        arc_list_t l;
        arc_list_b2b(&l, list);
        n = arc_dac_silence(&dac, psg);
        arc_list_psg(&l, psg, n);
        ay2sn_reset(&cv.snd);       // the console's sound chip again from the start
        return arc_list_end(&l);
    }
    if (!running) {
        mirror.sprite_turns = false;
        return mirror_frame(&mirror, &cv.vdp, SILENCE, sizeof SILENCE, list);
    }
    n = cv_sound(psg);
    mirror.sprite_turns = sprite_turns;
    return mirror_frame(&mirror, &cv.vdp, psg, n, list);
}
