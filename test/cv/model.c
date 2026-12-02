// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// test/cv/model.c -- the plugin's machine (src/cv.c) on the Mac, writing what
// MAME's ColecoVision writes through the kit's tools/mame-compare/dump.lua:
// a record a frame (test/cv/coleco.desc), the pictures, the instruction
// trace. test/cv/compare.sh runs both and compares them.
//
//   model BIOS CART [-frames N] [-script FILE] [-dump FILE] [-pix FILE]
//         [-pixevery N] [-sgm] [-trace FILE -tfrom F -tto F] [-lists FILE]
//         [-psg FILE] [-quiet]
//
// A frame ends where MAME calls frame_done: the screen's VBLANK, line 244.
// MAME's screen starts there, so frame n ends at cycle n * 59,736. Frame
// n's input events are set after frame n has run (tools/mame-compare/
// README.md), so the game reads them in frame n + 1, as in MAME.
//
// The picture is drawn as MAME's TMS9928A draws it: a line at a time, each
// at its own moment (37 pixels into the line, so line 244 + i at i * 228 +
// 24 cycles into the frame), from the video RAM and registers as they are
// then. The screen's 280 x 216 is the picture with a 12-pixel border.
// pixels() in frame_done gives the picture finished at the VBLANK before
// this one (the screen has just swapped its two bitmaps): the model writes
// the frame before's too (-pixlag 0 for the one just finished).
//
// -lists runs lib/tms9918's mirror as the plugin does (a list each frame,
// with the sound bytes from lib/ay2sn) and writes them as test/host/host.c
// does (lists.bin, for tools/mame-replay.sh), with the mirror's numbers at
// the end; -psg writes each frame's sound bytes. -turns sets the mirror's
// sprite_turns, as the plugin has it unless the player turned it off (the
// mirror decides which lists take turns).
//
// With -lists it also counts what the sprites do: the frames with more
// than 4 on a line, those where that leaves out a sprite with a colour,
// whether the game changes the order of its own table in those (it
// flickers its sprites itself), and the longest time a sprite stayed left
// out, by the machine's order and by the console's. A sprite is followed
// from frame to frame by its pattern and colour, as the nearest one to
// where it was. -cpix FILE writes the console's pictures every -pixevery frames
// (the machine's video RAM with the sprite table as the last list sent it),
// 256 x 192, for tools/png256.py.
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cv.h"
#include "mame_compare.h"
#include "tms9918.h"
#include "tms9918/mirror.h"
#include "z80/z80.h"

#define SCR_W     280
#define SCR_H     216
#define TOP       28                    // the first line MAME shows (40 - 12)
#define LEFT      25                    // and pixel (37 - 12)

static const uint32_t PALETTE[16] = {   // tms9928a.cpp's
    0x000000, 0x000000, 0x21C842, 0x5EDC78, 0x5455ED, 0x7D76FC, 0xD4524D, 0x42EBF5,
    0xFC5554, 0xFF7978, 0xD4C154, 0xE6CE80, 0x21B03B, 0xC95BBA, 0xCCCCCC, 0xFFFFFF};

static uint8_t bios[0x2000];
static uint8_t rom32[0x8000];
static uint8_t *rom;
static uint32_t rom_size;

// ---- the picture, a line at a time ------------------------------------------------------
static uint32_t drawing[SCR_H][SCR_W];  // this frame's, as the lines come
static uint32_t shown[SCR_H][SCR_W];    // the picture pixels() gives
static uint32_t finished[3][SCR_H][SCR_W];  // the last frames finished, newest first
static int pixlag = 1;                 // pixels() in frame_done: the picture finished a frame before
static uint8_t pic[TMS_H][TMS_W];
static bool pic_ok;                     // pic is the video RAM and registers as they are
static uint8_t pic_reg[8];
static uint8_t pic_vram[0x4000];        // the video RAM pic was drawn from

static void draw_line(int v) {          // MAME's update_line for line v
    const int row = v - TOP;
    if (row < 0 || row >= SCR_H) return;
    const tms_t *t = &cv.vdp;
    const uint32_t back = PALETTE[t->reg[7] & 15];
    const int y = v - 40;
    if (y < 0 || y >= 192 || !(t->reg[1] & 0x40)) {
        for (int x = 0; x < SCR_W; x++) drawing[row][x] = back;
        return;
    }
    // (the mirror takes the chip's dirty bits: the video RAM is compared instead)
    if (!pic_ok || memcmp(pic_reg, t->reg, 8) || memcmp(pic_vram, t->vram, sizeof pic_vram)) {
        tms_picture(t->vram, t->reg, pic);
        memcpy(pic_reg, t->reg, 8);
        memcpy(pic_vram, t->vram, sizeof pic_vram);
        pic_ok = true;
    }
    for (int x = 0; x < SCR_W; x++) {
        const int px = x - 12;
        drawing[row][x] = px < 0 || px >= 256 ? back : PALETTE[pic[y][px]];
    }
}

// ---- the sprites on the console ---------------------------------------------------------
static uint32_t frame_no;               // the frame running, from 1
typedef struct {
    uint8_t pat, col;
    int x, y, idx;
    uint32_t run, mrun;                 // frames in a row hidden on the console, and on the machine
} obj_t;
static obj_t objs[32], objs_new[32];
static int nobjs;
static uint32_t crowded, losing, closing, reordered, worst_run, worst_frame, worst_mrun, worst_mframe, long_runs,
    long_mruns;
static int worst_on_line;
static uint32_t worst_line;

// the sprite table's entries before the end mark, and how tall a sprite is; 0 if none are drawn
static int sprite_table(const tms_t *t, const uint8_t *sat, int *h) {
    const uint8_t r1 = t->reg[1];
    if (!(r1 & 0x40) || (r1 & 0x10)) return 0;
    *h = ((r1 & 2) ? 16 : 8) << (r1 & 1);
    int n = 0;
    while (n < 32 && sat[4 * n] != 208) n++;
    return n;
}

static int top_of(const uint8_t *e) { return (e[0] > 0xE0 ? e[0] - 256 : e[0]) + 1; }

// A sprite of colour 0 takes its place on a line but shows nothing: it can
// hide others, and isn't counted as hidden itself.
static void sprite_stats(const tms_t *t, const mirror_t *m) {
    const uint8_t *sat = &t->vram[(t->reg[5] & 0x7F) << 7];
    const uint8_t *con = m->sat_on ? m->sat : sat;          // the order the console's chip has
    int h = 8;
    const int n = sprite_table(t, sat, &h);
    int cn = n;
    if (m->sat_on) {
        cn = 0;
        while (cn < 32 && con[4 * cn] != 208) cn++;
    }
    int place[32];                                          // each machine entry's place in the console's table
    bool used[32] = {0};
    for (int i = 0; i < n; i++) {
        place[i] = 99;
        for (int p = 0; p < cn; p++)
            if (!used[p] && !memcmp(&sat[4 * i], &con[4 * p], 4)) {
                place[i] = p;
                used[p] = true;
                break;
            }
    }
    int on_line[192] = {0};
    bool hidden[32] = {0}, mhidden[32] = {0}, crowd = false;
    for (int i = 0; i < n; i++) {
        const int top = top_of(&sat[4 * i]);
        for (int y = top < 0 ? 0 : top; y < top + h && y < 192; y++) on_line[y]++;
    }
    for (int y = 0; y < 192; y++) {
        if (on_line[y] <= 4) continue;
        crowd = true;
        if (on_line[y] > worst_on_line) worst_on_line = on_line[y], worst_line = frame_no;
        for (int i = 0; i < n; i++) {
            const int top = top_of(&sat[4 * i]);
            if (y < top || y >= top + h || !(sat[4 * i + 3] & 15)) continue;
            int before = 0, mbefore = 0;                    // ahead of it on this line, on the console and the machine
            for (int k = 0; k < n; k++) {
                const int tk = top_of(&sat[4 * k]);
                if (k == i || y < tk || y >= tk + h) continue;
                before += place[k] < place[i];
                mbefore += k < i;
            }
            if (before >= 4) hidden[i] = true;
            if (mbefore >= 4) mhidden[i] = true;
        }
    }
    bool lose = false, close = false;
    for (int i = 0; i < n; i++) lose |= mhidden[i], close |= hidden[i];
    crowded += crowd;
    losing += lose;
    closing += close;
    // follow each sprite from the frame before
    bool taken[32] = {0};
    int moved = 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *e = &sat[4 * i];
        obj_t *o = &objs_new[i];
        o->pat = e[2];
        o->col = e[3];
        o->x = e[1] - (e[3] & 0x80 ? 32 : 0);
        o->y = top_of(e);
        o->idx = i;
        int best = -1, bd = 17;
        for (int k = 0; k < nobjs; k++) {
            if (taken[k] || objs[k].pat != o->pat || objs[k].col != o->col) continue;
            const int d = abs(objs[k].x - o->x) + abs(objs[k].y - o->y);
            if (d < bd) bd = d, best = k;
        }
        o->run = hidden[i] ? (best >= 0 ? objs[best].run : 0) + 1 : 0;
        o->mrun = mhidden[i] ? (best >= 0 ? objs[best].mrun : 0) + 1 : 0;
        if (best >= 0) {
            taken[best] = true;
            if (objs[best].idx != i && (o->col & 15)) moved++;
        }
        if (o->run > worst_run) worst_run = o->run, worst_frame = frame_no;
        long_runs += o->run == 2;
        long_mruns += o->mrun == 2;
        if (o->mrun > worst_mrun) worst_mrun = o->mrun, worst_mframe = frame_no;
    }
    if (lose && moved >= 2 && n == nobjs) reordered++;
    memcpy(objs, objs_new, sizeof objs);
    nobjs = n;
}

// the console's picture: the machine's video RAM with the table the console has
static void console_picture(FILE *f, const tms_t *t, const mirror_t *m) {
    static uint8_t vram[0x4000], cpic[TMS_H][TMS_W];
    static uint32_t rgb[TMS_H][TMS_W];
    memcpy(vram, t->vram, sizeof vram);
    if (m->sat_on) memcpy(&vram[m->sat_base & 0x3F80], m->sat, 128);
    tms_picture(vram, t->reg, cpic);
    for (int y = 0; y < TMS_H; y++)
        for (int x = 0; x < TMS_W; x++) rgb[y][x] = PALETTE[(t->reg[1] & 0x40) ? cpic[y][x] : t->reg[7] & 15];
    mc_pix(f, frame_no, TMS_W, TMS_H, &rgb[0][0]);
}

// ---- the trace ----------------------------------------------------------------------------
static FILE *trace;
static uint32_t tfrom, tto;

void cv_trace(void) {
    if (!trace || frame_no < tfrom || frame_no >= tto) return;
    z80_regs_t r;
    z80_regs(0, &r);
    fprintf(trace, "SP=%04X AF=%04X BC=%04X DE=%04X HL=%04X IX=%04X IY=%04X %04X:\n", r.sp, r.af, r.bc, r.de, r.hl,
            r.ix, r.iy, r.pc);
}

// ---- the controllers ----------------------------------------------------------------------
static unsigned held[4];                // STD_JOY1, STD_KEYPAD1, STD_JOY2, STD_KEYPAD2: 1 for pressed

static uint8_t key_lines(unsigned k) {  // coleco.cpp: two keys at once read as a third
    static const uint8_t AND[14] = {0x0a, 0x0d, 0x07, 0x0c, 0x02, 0x03, 0x0e, 0x05, 0x01, 0x0b, 0x06, 0x09, 0x04, 0x08};
    uint8_t d = 0x0F;
    for (int i = 0; i < 14; i++)
        if (k >> i & 1) d &= AND[i];
    return d;
}

static void pads(void) {
    for (int n = 0; n < 2; n++) {
        const unsigned j = held[n * 2], k = held[n * 2 + 1];
        const uint8_t joy = (uint8_t)(~j & 0x0F);
        const uint8_t fire = (uint8_t)(3 & ~((j & 0x40 ? 1 : 0) | (k & 0x4000 ? 2 : 0)));
        cv_pad(n, joy, fire, key_lines(k));
    }
}

static void event(const char *name, unsigned v) {
    static const char *const PORTS[4] = {":STD_JOY1", ":STD_KEYPAD1", ":STD_JOY2", ":STD_KEYPAD2"};
    for (int i = 0; i < 4; i++)
        if (!strcmp(name, PORTS[i])) {
            held[i] = v;
            pads();
            return;
        }
    fprintf(stderr, "model: the script names %s, which isn't a controller's port\n", name);
    exit(2);
}

// ---- files ---------------------------------------------------------------------------------
static uint8_t *load(const char *path, uint32_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc(n ? (size_t)n : 1);
    if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) {
        fprintf(stderr, "model: can't read %s\n", path);
        exit(2);
    }
    fclose(f);
    *size = (uint32_t)n;
    return p;
}

static void dump_record(FILE *f, bool sgm) {
    mc_begin(f, "CVFR", frame_no);
    uint16_t pc, sp, af, bc, de, hl, ix, iy;
    cv_regs(&pc, &sp, &af, &bc, &de, &hl, &ix, &iy);
    const uint16_t regs[8] = {sp, af, bc, de, hl, ix, iy, pc};
    for (int i = 0; i < 8; i++) mc_u16(f, regs[i]);
    for (uint32_t a = 0x0000; a <= 0x7FFF; a++) mc_u8(f, cv_peek((uint16_t)a));  // "memory"
    for (uint32_t a = 0x8000; a <= 0xFFBF; a++) mc_u8(f, cv_peek((uint16_t)a));  // "cartridge"
    mc_bytes(f, cv.vdp.vram, 0x4000);
    mc_bytes(f, cv.vdp.reg, 8);
    mc_u8(f, cv.vdp.status);
    uint32_t sn[8];
    for (int i = 0; i < 8; i++) sn[i] = cv.sn.reg[i];
    mc_entries(f, sn, 4, 8);
    if (sgm) mc_bytes(f, cv.ay, 16);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: model BIOS CART [-frames N] [-script F] [-dump F] [-pix F] [-pixevery N] [-sgm]\n"
                        "             [-trace F -tfrom F -tto F] [-lists F] [-psg F] [-quiet]\n");
        return 2;
    }
    uint32_t n;
    uint8_t *b = load(argv[1], &n);
    if (n != 0x2000) {
        fprintf(stderr, "model: %s is %u bytes, not 8192\n", argv[1], n);
        return 2;
    }
    memcpy(bios, b, sizeof bios);
    free(b);
    rom = load(argv[2], &rom_size);
    uint32_t frames = 600, pixevery = 0;
    const char *script_path = NULL, *dump_path = NULL, *pix_path = NULL, *trace_path = NULL, *lists_path = NULL,
               *psg_path = NULL, *cpix_path = NULL;
    bool sgm = false, quiet = false, turns = false;
    for (int i = 3; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "-sgm")) sgm = true;
        else if (!strcmp(a, "-quiet")) quiet = true;
        else if (!strcmp(a, "-turns")) turns = true;
        else if (!v) { fprintf(stderr, "model: %s needs a value\n", a); return 2; }
        else if (!strcmp(a, "-frames")) frames = (uint32_t)strtoul(v, NULL, 0), i++;
        else if (!strcmp(a, "-script")) script_path = v, i++;
        else if (!strcmp(a, "-dump")) dump_path = v, i++;
        else if (!strcmp(a, "-pix")) pix_path = v, i++;
        else if (!strcmp(a, "-pixevery")) pixevery = (uint32_t)strtoul(v, NULL, 0), i++;
        else if (!strcmp(a, "-pixlag")) pixlag = atoi(v) & 3, i++;
        else if (!strcmp(a, "-trace")) trace_path = v, i++;
        else if (!strcmp(a, "-tfrom")) tfrom = (uint32_t)strtoul(v, NULL, 0), i++;
        else if (!strcmp(a, "-tto")) tto = (uint32_t)strtoul(v, NULL, 0), i++;
        else if (!strcmp(a, "-lists")) lists_path = v, i++;
        else if (!strcmp(a, "-psg")) psg_path = v, i++;
        else if (!strcmp(a, "-cpix")) cpix_path = v, i++;
        else { fprintf(stderr, "model: what is %s?\n", a); return 2; }
    }
    mc_script_t script;
    if (mc_script_load(script_path, &script) != 0) {
        perror(script_path);
        return 2;
    }
    FILE *dump = dump_path ? fopen(dump_path, "wb") : NULL;
    FILE *pix = pix_path ? fopen(pix_path, "wb") : NULL;
    FILE *lists = lists_path ? fopen(lists_path, "wb") : NULL;
    FILE *psgf = psg_path ? fopen(psg_path, "wb") : NULL;
    FILE *cpix = cpix_path ? fopen(cpix_path, "wb") : NULL;
    trace = trace_path ? fopen(trace_path, "w") : NULL;
    if (!tto) tto = frames + 1;
    if ((dump_path && !dump) || (pix_path && !pix) || (trace_path && !trace) || (lists_path && !lists) ||
        (psg_path && !psgf) || (cpix_path && !cpix)) {
        perror("model");
        return 2;
    }

    // the cartridge: a MegaCart's banks stay where they were read (the PSRAM on the cart)
    cv_power(bios, rom, rom_size, rom32);
    for (int i = 0; i < 4; i++) held[i] = 0;
    pads();
    static mirror_t mirror;
    static uint8_t list[MIRROR_LIST_MAX];
    mirror_reset(&mirror);
    mirror.start_t = 660;
    mirror.sprite_turns = turns;
    uint32_t max_list = 0, behind = 0;

    // A frame's lines from its start (line 244, the VBLANK): line 244 + i at
    // pixel 37, as MAME times them. Its screen's times are whole
    // attoseconds: a pixel of the 5,369,317 Hz clock (clock() / 2, an
    // integer) is 186,243,427,236, a line 342 of them and a frame 89,604,
    // and a Z80 cycle (3,579,545 Hz) is 279,365,114,840. So MAME's frame is
    // 59,736.0056 cycles, not 59,736, and its frames run a cycle later every
    // 180 or so. Its scheduler runs the Z80 the whole cycles before a
    // timer's moment. The model follows those times exactly (frame_done,
    // the lines and F), so a long run stays with MAME's; the plugin keeps
    // the console's 59,736 (cv.h).
    typedef unsigned __int128 u128;
    const u128 PIX = 186243427236u, FRAME = PIX * 342 * 262, LINE = FRAME / 262, CYCLE = 279365114840u;
    for (frame_no = 1; frame_no <= frames; frame_no++) {
        const u128 start = (u128)(frame_no - 1) * FRAME;
        cv.next_vbl = (uint64_t)((start + 251 * LINE + 37 * PIX) / CYCLE);   // line 233's pixel 37: F
        for (int i = 0; i < 262; i++) {
            cv_run_to((uint64_t)((start + (u128)i * LINE + 37 * PIX) / CYCLE));
            draw_line((244 + i) % 262);
        }
        cv_run_to((uint64_t)((start + FRAME) / CYCLE));   // frame_done
        memmove(finished[1], finished[0], 2 * sizeof finished[0]);
        memcpy(finished[0], drawing, sizeof finished[0]);
        memcpy(shown, finished[pixlag], sizeof shown);
        if (trace) fprintf(trace, "-- frame %u\n", frame_no);
        if (pix && pixevery && frame_no % pixevery == 0) mc_pix(pix, frame_no, SCR_W, SCR_H, &shown[0][0]);
        if (dump) dump_record(dump, sgm);
        for (int i = 0; i < script.n; i++)
            if (script.ev[i].frame == frame_no) event(script.ev[i].name, script.ev[i].value);
        if (lists || psgf) {            // the plugin's list for this frame: the machine's sound now, and the mirror
            uint8_t psg[AY2SN_OUT_MAX];
            const int np = cv_sound(psg);
            if (psgf) {
                fputc(np, psgf);
                fwrite(psg, 1, (size_t)np, psgf);
            }
            if (lists) {
                const size_t len = mirror_frame(&mirror, &cv.vdp, psg, np, list);
                mc_list(lists, mc_frame_ms(frame_no, CV_FRAME, 3579545), list, len, MC_LIST_CONTROLLER2);
                if (mirror.cost > max_list) max_list = mirror.cost;
                behind += mirror.backlog != 0;
                sprite_stats(&cv.vdp, &mirror);
                if (cpix && pixevery && frame_no % pixevery == 0) console_picture(cpix, &cv.vdp, &mirror);
            }
        }
    }
    if (!quiet)
        printf("model: %u frames, %u F, SGM %s%s%s, %u bank switches%s\n", frames, cv.frames,
               cv.used & CV_USED_AY ? "AY " : "", cv.used & CV_USED_HI ? "24K " : "",
               cv.used & CV_USED_LO ? "8K" : "", cv.bank_switches, cv.used ? "" : " (the module not used)");
    if (lists && !quiet) {
        printf("model: lists: longest %u T, %u frames with a backlog, at most %u bytes behind\n", max_list, behind,
               mirror.max_backlog);
        printf("model: sprites: %u frames with more than 4 on a line (%d at most, frame %u); a sprite with a colour "
               "left out in %u by the machine (the game reorders its table in %u of those), in %u on the console\n",
               crowded, worst_on_line, worst_line, losing, reordered, closing);
        printf("model: sprites: a sprite left out %u frames in a row at most by the machine (to frame %u, %u times 2 or "
               "more), %u on the console (to frame %u, %u times 2 or more); turns %s, %u lists turned\n",
               worst_mrun, worst_mframe, long_mruns, worst_run, worst_frame, long_runs, turns ? "on" : "off",
               mirror.turned);
    }
    if (dump) fclose(dump);
    if (pix) fclose(pix);
    if (trace) fclose(trace);
    if (lists) fclose(lists);
    if (psgf) fclose(psgf);
    if (cpix) fclose(cpix);
    mc_script_free(&script);
    free(rom);
    return 0;
}
