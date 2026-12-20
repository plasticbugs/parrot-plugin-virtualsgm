// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// cv.c -- the ColecoVision, its Super Game Module and its cartridge (cv.h),
// wired to the kit's lib/z80 (MAME 0.288's Z80, included here as its README
// says), lib/tms9918's chip and lib/ay2sn's SN76489.
#include "cv.h"
#include "pcm.h"

#include <string.h>

#include "z80/z80.h"

cv_t cv;

static uint8_t rd_hook(uint16_t a);
static void wr_hook(uint16_t a, uint8_t v);
static uint8_t in_hook(uint16_t port);
static void out_hook(uint16_t port, uint8_t v);

#define Z80_CPUS 1
#define Z80_M1_CYCLES 5                         // coleco.cpp: z80_set_m1_cycles(4+1), a wait on each M1
#define Z80_RD(cpu, a) rd_hook(a)
#define Z80_WR(cpu, a, d) wr_hook(a, d)
#define Z80_IN(cpu, port) in_hook(port)
#define Z80_OUT(cpu, port, d) out_hook(port, d)
#define Z80_OUT_WAIT(cpu, port) ((((port) & 0xE0) == 0xE0) ? CV_PSG_WAIT : 0)   // the SN76489's READY
#if defined(CV_TRACE) && !defined(Z80_NO_TRACE)
#define Z80_TRACE(cpu) cv_trace()
#endif
#include "z80/z80.c"

#define PG_RD (z80_rd_page[0])
#define PG_WR (z80_wr_page[0])

static uint8_t page_ff[256];                    // past the end of a small cartridge
static const uint8_t page_00[256];              // nothing at 2000-5FFF

// ---- the memory map ------------------------------------------------------------------
static void map_lo(void) {                      // 0000-1FFF: the BIOS or the module's 8K
    for (int p = 0x00; p < 0x20; p++) {
        PG_RD[p] = cv.lo_on ? cv.sgm_lo + (p << 8) : cv.bios + (p << 8);
        PG_WR[p] = cv.lo_on ? cv.sgm_lo + (p << 8) : NULL;
    }
}

static void map_hi(void) {                      // 2000-7FFF: the module's 24K, or the console's 1K at 6000
    for (int p = 0x20; p < 0x80; p++) {
        uint8_t *m = cv.hi_on ? cv.sgm_hi + ((p - 0x20) << 8) : p >= 0x60 ? cv.ram + ((p & 3) << 8) : NULL;
        PG_RD[p] = m ? m : page_00;
        PG_WR[p] = m;
    }
}

static void map_bank(void) {                    // C000-FEFF: a MegaCart's bank (FF00-FFFF go through rd_hook)
    const uint8_t *b = cv.rom + (cv.bank << 14);
    for (int p = 0xC0; p < 0xFF; p++) PG_RD[p] = b + ((p - 0xC0) << 8);
}

static void map_cart(void) {
    for (int p = 0x80; p < 0x100; p++) PG_WR[p] = NULL;
    if (cv.banks > 2) {
        for (int p = 0x80; p < 0xC0; p++) PG_RD[p] = cv.fixed + ((p - 0x80) << 8);
        map_bank();
        PG_RD[0xFF] = NULL;
    } else {
        for (int p = 0x80; p < 0x100; p++) {
            const uint32_t off = (uint32_t)(p - 0x80) << 8;
            PG_RD[p] = off < cv.rom_size ? cv.rom + off : page_ff;
        }
    }
}

// a read of a page with nothing behind it: a MegaCart's FF00-FFFF (from
// cv.sel up, the read picks the bank first). Up to 64 banks as megacart.cpp
// does it; past that, the bank is the address's offset from cv.sel (the
// banks, rounded up to a power of 2, from FF80 or FF00), mirrored if the
// game has fewer
static uint8_t rd_hook(uint16_t a) {
    if (a < 0xFF00 || cv.banks <= 2) return 0;
    const uint32_t off = (uint32_t)a - 0x8000;
    if (a >= cv.sel) {
        const uint32_t b = cv.banks <= 64 ? off & (cv.banks - 1) : (a - cv.sel) % cv.banks;
        if (b != cv.bank) {
            cv.bank = b;
            map_bank();
        }
        cv.bank_switches++;
    }
    return cv.rom[(cv.bank << 14) + (a - 0xC000)];
}

static void wr_hook(uint16_t a, uint8_t v) {    // the BIOS, the cartridge, 2000-5FFF: nothing there
    (void)a;
    (void)v;
}

// ---- the ports -------------------------------------------------------------------------
static uint8_t pad_read(int n) {                // coleco.cpp's coleco_paddle_read, a standard controller
    if (cv.joy_mode) return (uint8_t)(0x30 | (cv.fire[n] & 1 ? 0x40 : 0) | (cv.joy[n] & 0x0F));
    return (uint8_t)(0x30 | (cv.fire[n] & 2 ? 0x40 : 0) | (cv.key[n] & 0x0F));
}

static uint8_t in_hook(uint16_t port) {
    const uint8_t p = (uint8_t)port;
    switch (p & 0xE0) {
    case 0xA0:
        if (!(p & 1)) return tms_read_data(&cv.vdp);
        {
            const uint8_t s = tms_read_status(&cv.vdp);     // (the lines up to the beam first: beam(), below)
            z80_set_nmi(0, tms_irq(&cv.vdp));   // F cleared: the line falls
            return s;
        }
    case 0xE0: return pad_read(p >> 1 & 1);
    default: break;
    }
    if (p == 0x52) {                            // the AY's register, as an AY-3-8910 reads it back
        static const uint8_t MASK[16] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
                                         0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF};
        return cv.ay_on ? (uint8_t)(cv.ay[cv.ay_latch] & MASK[cv.ay_latch]) : 0xFF;
    }
    return 0xFF;                                // (coleco.cpp: unmap_value_high)
}

static void out_hook(uint16_t port, uint8_t v) {
    const uint8_t p = (uint8_t)port;
    switch (p & 0xE0) {
    case 0x80: cv.joy_mode = false; return;
    case 0xA0:
        if (p & 1) {
            tms_write_ctrl(&cv.vdp, v);
            z80_set_nmi(0, tms_irq(&cv.vdp));   // R1's interrupt bit may have changed
        } else {
            tms_write_data(&cv.vdp, v);
        }
        return;
    case 0xC0: cv.joy_mode = true; return;
    case 0xE0:
        ay2sn_sn_write(&cv.sn, v);
        pcm_sn(cv_now(), &cv.sn);           // volumes written fast are samples (pcm.h)
        return;
    default: break;
    }
    switch (p) {                                // the module (sgm.cpp)
    case 0x50:
        cv.ay_on = (v >> 4) == 0;               // an AY-3-8910 listens only when the top bits are 0
        if (cv.ay_on) cv.ay_latch = v & 15;
        break;
    case 0x51:
        if (cv.ay_on) {
            cv.ay[cv.ay_latch] = v;
            if (cv.ay_latch == 13) cv.ay_env_restarts++;
            if (cv.ay_latch >= 7 && cv.ay_latch <= 10) pcm_ay(cv_now(), cv.ay);
            cv.used |= CV_USED_AY;
        }
        break;
    case 0x53:
        cv.hi_on = v & 1;
        if (cv.hi_on) cv.used |= CV_USED_HI;
        map_hi();
        break;
    case 0x7F:
        cv.lo_on = !(v & 2);
        if (cv.lo_on) cv.used |= CV_USED_LO;
        map_lo();
        break;
    default: break;
    }
}

// ---- the machine ---------------------------------------------------------------------------
// The picture lines the video chip has drawn so far this frame, for
// lib/tms9918's status a line at a time (5S, C and the fifth sprite's
// number, as MAME's TMS9928A works them out): F comes at cv.next_vbl, which
// cv_run_to() moves on to the next frame's right after tms_vblank().
static int beam(void *ctx) {
    (void)ctx;
    return tms_lines_by(z80_total(0), cv.next_vbl);
}

void cv_power(const uint8_t *bios, const uint8_t *rom, uint32_t size, uint8_t *rom32) {
    memset(&cv, 0, sizeof cv);
    memset(page_ff, 0xFF, sizeof page_ff);
    tms_reset(&cv.vdp);
    cv.vdp.beam = beam;
    ay2sn_sn_reset(&cv.sn);
    ay2sn_reset(&cv.snd);
    cv.bios = bios;
    if (size > CV_ROM_MAX) size = CV_ROM_MAX;
    cv.rom_size = size;
    cv.banks = size >> 14;                      // megacart.cpp: more than 2 banks is a MegaCart
    if (size > 0x8000 && cv.banks > 2) {
        cv.sel = 0xFFC0;
        if (cv.banks > 64) {
            uint32_t span = 128;
            while (span < cv.banks) span <<= 1;
            cv.sel = 0x10000 - span;
        }
        cv.rom = rom;
        memcpy(rom32, rom + ((cv.banks - 1) << 14), 0x4000);
        cv.fixed = rom32;
    } else {
        cv.banks = 0;
        if (rom != rom32) memcpy(rom32, rom, size);
        if (size < 0x8000) memset(rom32 + size, 0xFF, 0x8000 - size);
        cv.rom = rom32;
    }
    for (int i = 0; i < 2; i++) cv.joy[i] = cv.fire[i] = cv.key[i] = 0xFF;
    map_lo();
    map_hi();
    map_cart();
    z80_start(0);
    z80_reset(0);
    cv.next_vbl = CV_FIRST_VBLANK;
    pcm_reset();
}

void cv_pad(int n, uint8_t joy, uint8_t fire, uint8_t key) {
    cv.joy[n & 1] = joy;
    cv.fire[n & 1] = fire;
    cv.key[n & 1] = key;
}

uint64_t cv_now(void) { return z80_total(0); }

static void vblank(void) {
    tms_vblank(&cv.vdp);                        // the frame's last lines, then F
    z80_set_nmi(0, tms_irq(&cv.vdp));
    cv.frames++;
}

void cv_run_to(uint64_t t) {
    for (;;) {
        uint64_t now = z80_total(0);
        const uint64_t stop = t < cv.next_vbl ? t : cv.next_vbl;
        if (now < stop) {
            z80_run(0, (int)(stop - now));
            now = z80_total(0);
        }
        if (now >= cv.next_vbl) {
            vblank();
            cv.next_vbl += CV_FRAME;
        }
        if (now >= t) return;
    }
}

void cv_frame(void) { cv_run_to(cv.next_vbl); }

int cv_sound(uint8_t out[AY2SN_OUT_MAX]) {
    ay2sn_voice_t v[3];
    ay2sn_noise_t noise;
    ay2sn_sn_in(&cv.sn, v, &noise);
    const ay2sn_in_t in = {cv.ay, cv.ay_env_restarts, v, 3, &noise};
    return ay2sn_frame(&cv.snd, &in, out);
}

uint8_t cv_peek(uint16_t a) {
    const uint8_t *p = PG_RD[a >> 8];
    if (p) return p[a & 0xFF];
    if (a >= 0xFF00 && cv.banks > 2) return cv.rom[(cv.bank << 14) + (a - 0xC000)];
    return 0;
}

void cv_regs(uint16_t *pc, uint16_t *sp, uint16_t *af, uint16_t *bc, uint16_t *de, uint16_t *hl, uint16_t *ix,
             uint16_t *iy) {
    z80_regs_t r;
    z80_regs(0, &r);
    *pc = r.pc;
    *sp = r.sp;
    *af = r.af;
    *bc = r.bc;
    *de = r.de;
    *hl = r.hl;
    *ix = r.ix;
    *iy = r.iy;
}
