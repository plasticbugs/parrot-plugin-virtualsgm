// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// test/bench.c -- the plugin's work for one list, for tools/armcount: a
// frame of the machine (src/cv.c), its sound (cv_sound) and the mirror's
// list, as src/main.c's loop does them, with the sprite turns on as the
// plugin has them at first. test/bench.sh builds it and makes its data:
//
//   bench_data   "SGMB", the cart's size, the script's size (u32 each,
//                little-endian), the BIOS (8K), the cart when it's 32K or
//                less, then the script: test/cv/start.txt's "frame port hex"
//                lines (or another's), the controllers as MAME's ports have them
//   0x11000000   a MegaCart (more than 32K): the PSRAM, as on the cart
//                (--load 0x11000000=FILE), with its cache misses counted;
//                on the computer (BENCH_HOST), BENCH_PSRAM=FILE puts it in
//                the stand-in PSRAM
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "benchclock.h"
#include "cv.h"
#include "cvpsram.h"
#include "tms9918/mirror.h"

#define PSRAM ((const uint8_t *)CVPSRAM_CACHED)

uint8_t bench_data[12 + 0x2000 + 0x8000 + 0x4000];

static uint8_t rom32[0x8000];
static mirror_t mirror;
static uint8_t list[MIRROR_LIST_MAX];
static uint32_t frame;

// the script: test/cv/model.c's controllers
typedef struct {
    uint32_t frame;
    uint8_t port;
    uint32_t v;
} ev_t;
static ev_t evs[512];
static int nev;
static unsigned held[4];                // STD_JOY1, STD_KEYPAD1, STD_JOY2, STD_KEYPAD2

static uint8_t key_lines(unsigned k) {
    static const uint8_t AND[14] = {0x0a, 0x0d, 0x07, 0x0c, 0x02, 0x03, 0x0e, 0x05, 0x01, 0x0b, 0x06, 0x09, 0x04, 0x08};
    uint8_t d = 0x0F;
    for (int i = 0; i < 14; i++)
        if (k >> i & 1) d &= AND[i];
    return d;
}

static void pads(void) {
    for (int n = 0; n < 2; n++) {
        const unsigned j = held[n * 2], k = held[n * 2 + 1];
        cv_pad(n, (uint8_t)(~j & 0x0F), (uint8_t)(3 & ~((j & 0x40 ? 1 : 0) | (k & 0x4000 ? 2 : 0))), key_lines(k));
    }
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void script(const char *s, uint32_t n) {
    static char line[96];
    for (uint32_t i = 0; i < n && nev < 512;) {
        uint32_t k = 0;
        while (i < n && s[i] != '\n' && k < sizeof line - 1) line[k++] = s[i++];
        line[k] = 0;
        i++;
        static const char *const PORTS[4] = {":STD_JOY1", ":STD_KEYPAD1", ":STD_JOY2", ":STD_KEYPAD2"};
        unsigned f, v;
        char name[32];
        if (line[0] == '#' || sscanf(line, "%u %31s %x", &f, name, &v) != 3) continue;
        for (int p = 0; p < 4; p++)
            if (!strcmp(name, PORTS[p])) evs[nev++] = (ev_t){f, (uint8_t)p, v};
    }
}

// one list's work: as src/main.c's loop
static void bench_list(void) {
    frame++;
    for (int i = 0; i < nev; i++)       // (MAME's frame n's events are read in frame n + 1)
        if (evs[i].frame + 1 == frame) held[evs[i].port] = evs[i].v;
    pads();
    cv_frame();
    uint8_t psg[AY2SN_OUT_MAX];
    const int n = cv_sound(psg);

    mirror_frame(&mirror, &cv.vdp, psg, n, list);
}

#ifdef BENCH_HOST
#include <stdlib.h>
void bench_mark(void) {
    static uint32_t lists, limit, t0;
    if (!limit) {
        const char *n = getenv("BENCH_LISTS");
        limit = n && atoi(n) > 0 ? (uint32_t)atoi(n) : 600;
        t0 = bench_us();
    }
    if (++lists >= limit) {
        printf("%u lists in %u ms on this computer; %u bank switches, %u lists turned\n", (unsigned)lists,
               (unsigned)((bench_us() - t0) / 1000), (unsigned)cv.bank_switches, (unsigned)mirror.turned);
        exit(0);
    }
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
#endif

int main(void) {
    bench_load(bench_data, sizeof bench_data);
    if (memcmp(bench_data, "SGMB", 4)) return 1;
    const uint32_t size = le32(bench_data + 4), slen = le32(bench_data + 8);
    const uint8_t *bios = bench_data + 12;
    const bool big = size > sizeof rom32;
    if (!big) memcpy(rom32, bench_data + 12 + 0x2000, size);
#ifdef BENCH_HOST
    if (big) {
        FILE *f = getenv("BENCH_PSRAM") ? fopen(getenv("BENCH_PSRAM"), "rb") : NULL;
        if (!f || fread((void *)PSRAM, 1, size, f) != size) return 1;
        fclose(f);
    }
#endif
    script((const char *)bench_data + 12 + 0x2000 + (big ? 0 : size), slen);
    cv_power(bios, big ? PSRAM : rom32, size, rom32);
    mirror_reset(&mirror);
    mirror.start_t = 660;
    mirror.sprite_turns = true;         // as the plugin has them at first
    for (;;) {
        bench_list();
        bench_mark();
    }
}

#ifndef BENCH_HOST
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
void *_sbrk(int n) {
    (void)n;
    return (void *)-1;
}
#endif
