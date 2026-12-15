// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// cv.h -- a ColecoVision with the Super Game Module and the MegaCart, as
// MAME 0.288 has them (src/mame/coleco/coleco.cpp, the expansion's sgm.cpp,
// the cartridge slot's megacart.cpp and std.cpp), on the kit's lib/z80,
// lib/tms9918 and lib/ay2sn.
//
//   memory   0000-1FFF the BIOS, or the module's 8K of RAM (port 7F, bit 1 clear)
//            2000-7FFF the module's 24K of RAM (port 53, bit 0), or else
//                      nothing (reads 0) and the console's 1K at 6000,
//                      mirrored to 7FFF
//            8000-FFFF the cartridge: up to 32K as it is (0xFF past its end),
//                      or a MegaCart: its last 16K at 8000, at C000 the bank
//                      a read of FFC0-FFFF picks (bank 0 at power on). A
//                      MegaCart of more than 64 banks (1 MB, MAME's most)
//                      picks with the top addresses, as many as its banks
//                      rounded up to a power of 2: FF80-FFFF for 128 (2 MB),
//                      FF00-FFFF for 256 (4 MB). MAME doesn't have those:
//                      that is the 4 MB carts' own scheme
//   ports    80-9F out: the controllers read the keypad   A0-BF the video chip
//            C0-DF out: the controllers read the stick    E0-FF out: the SN76489,
//            E0-FF in: controller 1 (A1 low) or 2         which holds the Z80 32
//            50/51/52 the module's AY (register, write,   cycles after each write
//            read); 53 and 7F its RAM                     (MAME's READY)
//
// The Z80 waits a cycle on each opcode fetch (MAME's z80_set_m1_cycles(4+1)).
// The video chip's interrupt is the Z80's NMI, and it comes where MAME's
// TMS9928A sets F: line 233 of 262, 37 pixels into it. MAME's screen starts
// at its VBLANK, line 244, so that is 251 lines and 37 pixels after power
// on, cycle 57,252 (and 59,736 cycles apart after that), and each frame of
// MAME's ends at a multiple of 59,736.
//
// The board is a singleton (lib/z80 keeps its registers in statics): one
// machine, `cv`, in cv.c.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "ay2sn/ay2sn.h"
#include "tms9918/tms.h"

#define CV_FRAME        59736           // Z80 cycles a frame: 262 lines of 228
#define CV_FIRST_VBLANK 57252           // where F is first set: ((262 - 244 + 233) * 342 + 37) * 2 / 3 = 57,252.67, as MAME slices it
#define CV_ROM_MAX      (1u << 22)      // 256 banks of 16K, all FF00-FFFF can pick
#define CV_PSG_WAIT     28              // MAME stops the Z80 at the write and lets it go 32 cycles later; lib/z80
                                        // takes a wait after the access, before its 4 I/O cycles: 32 - 4

// what the game did with the module, for the note
#define CV_USED_AY  1
#define CV_USED_HI  2                   // the 24K
#define CV_USED_LO  4                   // the 8K over the BIOS

typedef struct {
    tms_t vdp;                          // the machine's TMS9928A (the console's chip draws it: mirror.h)
    ay2sn_sn_t sn;                      // its SN76489, as the game wrote it
    ay2sn_t snd;                        // the console's SN76489, as the lists leave it
    uint8_t ay[16];                     // the module's AY-3-8910, as written
    uint8_t ay_latch;
    bool ay_on;                         // the AY listens (the address's top bits were 0)
    uint32_t ay_env_restarts;           // register 13 writes
    uint8_t ram[0x400];                 // the console's 1K
    uint8_t sgm_lo[0x2000];             // the module's 8K, over the BIOS
    uint8_t sgm_hi[0x6000];             // and its 24K at 2000
    bool lo_on, hi_on;
    bool joy_mode;                      // the controllers read the stick (port C0) or the keypad (port 80)
    uint8_t joy[2], fire[2], key[2];    // as the frame kernel reports them: low is pressed
    const uint8_t *bios;                // 8K
    const uint8_t *rom;                 // the cartridge: up to 32K, or a MegaCart's every bank
    uint32_t rom_size;
    const uint8_t *fixed;               // a MegaCart's last bank, which sits at 8000 (in SRAM)
    uint32_t banks, bank;               // a MegaCart's banks (more than 2), and the one at C000
    uint32_t sel;                       // the first address that picks a bank: FFC0, or FF80 or FF00 past 64 banks
    uint64_t next_vbl;                  // the cycle the next F comes at
    uint32_t frames;                    // F set so far
    uint32_t bank_switches;             // MegaCart banks picked
    uint8_t used;                       // CV_USED_*
} cv_t;

extern cv_t cv;

// Power on, with the BIOS (8K) and the cartridge. A cartridge of 32K or less
// is read where it is (rom32 holds 32K, padded with 0xFF past size); a
// MegaCart's banks are read at rom (the PSRAM on the cart), and its last
// bank is copied to rom32 first, since it is read most.
void cv_power(const uint8_t *bios, const uint8_t *rom, uint32_t size, uint8_t *rom32);

// Runs to the next F: the Z80 to it, then F set (with the fifth sprite and
// the collision worked out, tms.h) and the NMI line following it.
void cv_frame(void);
// Runs to cycle t (from power on), with every F on the way.
void cv_run_to(uint64_t t);
uint64_t cv_now(void);

// controller n (0 or 1), as cvf_input() gives it: joy bits 0-3 up, right,
// down, left; fire bit 0 left, bit 1 right; key the keypad's 4 lines ($F
// none). Low is pressed.
void cv_pad(int n, uint8_t joy, uint8_t fire, uint8_t key);

// The console's sound bytes for now (ay2sn): the game's SN76489 with the
// module's AY on top. Returns how many (AY2SN_OUT_MAX at most).
int cv_sound(uint8_t out[AY2SN_OUT_MAX]);

// a byte as the Z80 would read it now, without the MegaCart's switch (for
// dumps and tests)
uint8_t cv_peek(uint16_t a);

// the Z80's registers (lib/z80's), for tests
struct z80_regs_s;
void cv_regs(uint16_t *pc, uint16_t *sp, uint16_t *af, uint16_t *bc, uint16_t *de, uint16_t *hl, uint16_t *ix,
             uint16_t *iy);

#ifdef CV_TRACE
// before each instruction, on the Mac (test/model): the board's own
void cv_trace(void);
#endif
