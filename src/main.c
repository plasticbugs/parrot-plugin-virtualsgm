// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// virtualSGM: a ColecoVision with the Super Game Module, run on the cart,
// so the module's games play on a console that doesn't have one.
//
// The machine is cv.c: MAME 0.288's ColecoVision, its Super Game Module and
// its MegaCart, on the kit's lib/z80. Its video chip is the console's chip,
// so nothing is drawn here: lib/tms9918's mirror copies the machine's video
// RAM and registers to the console's, a frame kernel list a TV frame, and
// the console draws them (references/porting.md, "Machines with the
// console's chips"). The game's SN76489 and the module's AY go out on the
// console's SN76489 through lib/ay2sn.
//
//   core 1  the SDK's: it serves the frame kernel, which runs one list a
//           TV frame and reports both controllers (CONTROLLER2)
//   core 0  this loop: a frame of the machine for each frame the console
//           starts, then its list
//
// USB pads (PADS) play as the console's controllers: see "USB pads" below.
//
// Sprites: the console's video chip draws 4 sprites on a line, as the
// machine's did. With the mirror's sprite turns on (lib/tms9918, "More than
// 4 sprites on a line"), the ones a crowded line leaves out take turns
// with the others, so every sprite is seen, flickering. The mirror turns
// them only when the game keeps the same sprite with a colour off a line
// and doesn't flicker its sprites itself. On at first; both fire buttons
// and # held for a second switch them off and on again, and /SGM/SGM.SAV
// keeps the choice for the next game.
//
// Files: the BIOS, NEEDS /BIOS/COLECO.ROM (never shipped: firmware 1.9 and
// later copy the console's there), wherever the menu found it (firmware
// 1.11), or under an older menu from /BIOS/COLECO.ROM. A game is the file the menu opened the
// plugin with (.sgm, or .rom and .col from firmware 1.9), or, started from
// Apps, the one picked from the list of /SGM's .rom, .col and .sgm files.
// Up to 32K stays in SRAM; a MegaCart (more than 32K, up to 1 MB) goes in
// the PSRAM, with its fixed bank copied to SRAM.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvdiag.h"             // a crash becomes a note on the menu's bottom line
#include "cvframes.h"
#include "cvinput.h"
#include "cvplayers.h"
#include "cvpsram.h"
#include "cvsd.h"
#include "cvusb.h"
#include "gbkernel.h"           // made by the build: the frame kernel
#include "handoff.h"

#include "cv.h"
#include "screen.h"
#include "tms9918/mirror.h"

#define HOME      "/SGM"
#define BIOS_PATH CVPLUGIN_NEED0         // "/BIOS/COLECO.ROM", CMakeLists.txt's NEEDS
#define BIOS_SIZE 0x2000

static uint8_t bios[BIOS_SIZE];
static uint8_t rom32[0x8000];           // a cartridge up to 32K, or a MegaCart's fixed bank
static mirror_t mirror;
static uint8_t list[MIRROR_LIST_MAX];
static size_t list_len;
static fs_t fs;                         // (static: the file system's structures are big)
static fs_file_t game;
static uint8_t sector[512];
static bool card_ok, bios_ok, psram_ok;
static bool bios_wrong, bios_menu;      // the menu gave the BIOS (firmware 1.11), and it isn't one

// ---- the settings file -------------------------------------------------------------------
// /SGM/SGM.SAV, 512 bytes: SET_MAGIC, then the sprite turns (1 on, 0 off).
// Read at the start; written a second after the player changes it, and on
// the way back to the menu if that write hasn't happened yet.
#define SET_FILE  "SGM.SAV"
#define SET_MAGIC "SGMSET01"
static fs_file_t set_f;
static bool set_ok, set_dirty, sprite_turns = true;
static uint32_t set_changed;            // the frame it changed at

static int make_folder(const char *path) {      // (tools/new-plugin.py's): a level at a time
    char up[64] = "/";
    for (const char *p = path; *p;) {
        if (*p == '/') {
            p++;
            continue;
        }
        uint16_t name[32];
        int n = 0;
        for (; p[n] && p[n] != '/' && n < 32; n++) name[n] = (uint8_t)p[n];
        fs_file_t dir;
        bool made;
        const int r = fs_mkdir(&fs, up, name, n, &dir, &made);
        if (r != FS_OK) return r;
        p += n;
        snprintf(up, sizeof up, "%.*s", (int)(p - path), path);
    }
    return FS_OK;
}

static void settings_write(void) {
    if (!set_ok || !set_dirty) return;
    memset(sector, 0, sizeof sector);
    memcpy(sector, SET_MAGIC, 8);
    sector[8] = sprite_turns;
    if (fs_open(&fs, &set_f) == FS_OK) fs_write_sec(&fs, 0, sector);   // (the game's file was the open one)
    set_dirty = false;
}

static void settings_start(void) {      // found, or made with the folder; its contents if they are ours
    uint16_t name[8];
    int n = 0;
    for (; SET_FILE[n]; n++) name[n] = (uint8_t)SET_FILE[n];
    bool made;
    if (make_folder(HOME) != FS_OK || fs_create(&fs, HOME, name, n, 512, &set_f, &made) != FS_OK ||
        fs_open(&fs, &set_f) != FS_OK)
        return;
    set_ok = true;
    if (!made && cvsd_read(fs_lba(&fs, 0), sector) && !memcmp(sector, SET_MAGIC, 8)) {
        sprite_turns = sector[8] != 0;
    } else {                                    // new, or not ours: the defaults, written now
        set_dirty = true;
        settings_write();
    }
}


static const uint8_t SILENCE[4] = {0x9F, 0xBF, 0xDF, 0xFF};

// ---- the note --------------------------------------------------------------------------
static char game_name[16];              // the game's name for the note: the file's, without its extension

static void note(const char *fmt, ...) {
    static char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    s[32] = 0;
    cvf_note(s);
}

static void set_game_name(const char *path) {
    const char *slash = strrchr(path, '/');
    const char *n = slash ? slash + 1 : path;
    size_t len = strlen(n);
    const char *dot = strrchr(n, '.');
    if (dot && dot != n) len = (size_t)(dot - n);
    for (size_t i = 1; i + 1 < len; i++)        // "Donkey Kong (1982)": Donkey Kong
        if (n[i] == ' ' && (n[i + 1] == '(' || n[i + 1] == '[')) {
            len = i;
            break;
        }
    if (len > sizeof game_name - 1) len = sizeof game_name - 1;
    memcpy(game_name, n, len);
    game_name[len] = 0;
}

// ---- the card --------------------------------------------------------------------------
static bool has_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot || strlen(dot) != 4) return false;
    char e[4];
    for (int i = 0; i < 3; i++) e[i] = (char)(dot[1 + i] | 0x20);
    e[3] = 0;
    return !strcmp(e, "rom") || !strcmp(e, "col") || !strcmp(e, "sgm");
}

// Reads the open file's size bytes into dst (or the PSRAM), the task
// function between sectors.
static bool read_file(uint8_t *dst, uint32_t size, bool psram) {
    const uint32_t sectors = (size + 511) / 512;
    for (uint32_t k = 0; k < sectors; k++) {
        cvf_task(time_us_32());
        const uint32_t lba = fs_lba(&fs, k);
        if (!lba || !cvsd_read(lba, sector)) return false;
        const uint32_t n = size - k * 512 < 512 ? size - k * 512 : 512;
        memcpy((psram ? CVPSRAM_CACHED : dst) + k * 512, sector, n);
    }
    return true;
}

// The BIOS: need 0 as the menu found it, or from an older menu at
// BIOS_PATH, where it has always been. The menu's file must look like a
// ColecoVision BIOS: 8K, starting with LD SP,$73B9 (31 B9 73), as every
// one does (MAME's coleco and colecoa, the SVI-603's, the Dina's; the
// console's own, as firmware 1.9 and later copy it, whatever its version,
// even with a byte misread elsewhere). The user may have picked another
// file, such as an 8K game (55 AA or AA 55 at its start). If it isn't one,
// the menu is told (cvsd_need_bad), and asks for it again next time.
// (BIOS_PATH from an older menu is taken as before, any 8K file: the
// tests' stand-in BIOS is one.)
static bool load_bios(void) {
    fs_file_t e;
    bios_menu = cvsd_need(0, &e) != NULL;
    if (!bios_menu && (fs_find(&fs, BIOS_PATH, &e) != FS_OK || e.is_dir || e.size != BIOS_SIZE)) return false;
    if (e.size == BIOS_SIZE) {
        if (fs_open(&fs, &e) != FS_OK || !read_file(bios, BIOS_SIZE, false)) return false;
        if (!bios_menu) return true;
        if (bios[0] == 0x31 && bios[1] == 0xB9 && bios[2] == 0x73) return true;
    }
    bios_wrong = true;                  // the menu's file, and not the BIOS
    cvsd_need_bad(0);
    return false;
}

// ---- the list of games ----------------------------------------------------------------------
#define MAX_GAMES 256
#define LIST_ROW  3                     // the list's first row
#define LIST_ROWS 18
typedef struct {
    char name[48];                      // as shown: the long name, cut
    uint32_t size, clus;
    uint8_t contig;
} entry_t;
static entry_t games[MAX_GAMES];
static int ngames, sel, top;
static bool more_games;                 // the folder had more than MAX_GAMES

static int name_cmp(const char *a, const char *b) {
    for (;; a++, b++) {
        const int ca = *a >= 'A' && *a <= 'Z' ? *a | 0x20 : *a, cb = *b >= 'A' && *b <= 'Z' ? *b | 0x20 : *b;
        if (ca != cb || !ca) return ca - cb;
    }
}

static void scan_games(void) {
    static fs_dir_t d;
    fs_file_t e;
    ngames = 0;
    if (fs_dir_open_path(&fs, &d, HOME) != FS_OK) return;
    while (fs_dir_next(&fs, &d, &e) == 1) {
        cvf_task(time_us_32());
        const char *n = d.lname[0] ? d.lname : e.name;
        if (e.is_dir || n[0] == '.' || (e.attr & (FS_A_HIDDEN | FS_A_SYSTEM)) || !has_ext(n) || !e.size) continue;
        if (ngames == MAX_GAMES) {
            more_games = true;
            break;
        }
        entry_t *g = &games[ngames];
        snprintf(g->name, sizeof g->name, "%.47s", n);
        g->size = (uint32_t)e.size;
        g->clus = e.first_clus;
        g->contig = e.contig;
        int i = ngames++;                   // kept sorted as they come
        while (i > 0 && name_cmp(games[i - 1].name, g->name) > 0) i--;
        if (i != ngames - 1) {
            const entry_t t = *g;
            memmove(&games[i + 1], &games[i], (size_t)(ngames - 1 - i) * sizeof games[0]);
            games[i] = t;
        }
    }
}

// ---- the screens ------------------------------------------------------------------------
static const char *message = "";        // the line under the list

static void draw_list(void) {
    scr_clear();
    scr_text(0, 1, 38, "virtualSGM", false);
    if (!card_ok) {
        scr_text(3, 1, 38, "The card didn't start.", false);
    } else if (bios_wrong) {
        scr_text(3, 1, 38, "That isn't the ColecoVision BIOS.", false);
        scr_text(4, 1, 38, "Pick it again next time.", false);
    } else if (!bios_ok) {
        scr_text(3, 1, 38, "This needs the ColecoVision BIOS in", false);
        scr_text(4, 1, 38, BIOS_PATH " on the card (8K).", false);
        scr_text(6, 1, 38, "Start the cart once with firmware 1.9", false);
        scr_text(7, 1, 38, "or later to copy it there, or put your", false);
        scr_text(8, 1, 38, "own copy there.", false);
    } else if (!ngames) {
        scr_text(3, 1, 38, "No games in " HOME " on the card.", false);
        scr_text(5, 1, 38, "Put ColecoVision games there as .rom,", false);
        scr_text(6, 1, 38, ".col or .sgm files.", false);
    } else {
        for (int r = 0; r < LIST_ROWS && top + r < ngames; r++) {
            const int i = top + r;
            char s[40];
            const char *n = games[i].name;
            if (strlen(n) > 36) snprintf(s, sizeof s, "%.33s...", n);
            else snprintf(s, sizeof s, "%s", n);
            scr_text(LIST_ROW + r, 0, 40, NULL, i == sel);
            scr_text(LIST_ROW + r, 1, 38, s, i == sel);
        }
        char c[40];
        snprintf(c, sizeof c, "%d game%s%s", ngames, ngames == 1 ? "" : "s", more_games ? " (the first 256)" : "");
        scr_text(1, 1, 38, c, false);
        scr_text(23, 1, 38, "Stick: choose   Fire: play", false);
    }
    scr_text(22, 1, 38, message, false);
}

static void draw_message(const char *line1, const char *line2) {
    scr_clear();
    scr_text(0, 1, 38, "virtualSGM", false);
    scr_text(3, 1, 38, line1, false);
    scr_text(4, 1, 38, line2, false);
}

// ---- USB pads ----------------------------------------------------------------------------
// A USB pad, through a powered hub, is a ColecoVision controller, laid out
// as in the cart's menu: the d-pad or left stick is the stick, B (the
// bottom face button, whatever its label) the left fire, A (the right one)
// the right fire, X (the top one) the keypad's * and Y (the left one) its
// #. Games are started from the keypad's numbers, so plus (Start) is 1, L
// 2, R 3, ZL 4 and ZR 5. Pad 1 is controller 1 and pad 2 controller 2;
// Select held and R pressed makes a pad controller 2, Select and L
// controller 1 again (cvplayers.h). The console's controller in the same
// port still plays: a press on either counts, and a key on the console's
// keypad goes before the pad's.
static cvplayers_t players;

// a keypad key (0-9, CVIN_STAR, CVIN_HASH) -> its 4 lines as the console reads them
static uint8_t key_lines(int k) {
    static const uint8_t lines[12] = {0x0A, 0x0D, 0x07, 0x0C, 0x02, 0x03, 0x0E, 0x05, 0x01, 0x0B, 0x09, 0x06};
    return lines[k];
}

// the pads' state onto the controllers' (low is pressed, as cvf_input() gives them)
static void pads_in(uint8_t joy[2], uint8_t fire[2], uint8_t key[2]) {
    static const struct { uint32_t button; int8_t key; } KEYS[] = {
        {GP_NORTH, CVIN_STAR}, {GP_WEST, CVIN_HASH}, {GP_PLUS, 1},
        {GP_L, 2}, {GP_R, 3}, {GP_ZL, 4}, {GP_ZR, 5},
    };
    for (int n = 0; n < CVUSB_PAD_MAX; n++) {
        gamepad_t g;
        if (!cvusb_pad(n, &g)) continue;
        const int c = cvplayers_pad(&players, n, &g);     // (takes the L or R that swapped)
        const uint32_t b = g.buttons, d = cvusb_pad_dirs(&g);
        if (d & GP_UP) joy[c] &= (uint8_t)~1;
        if (d & GP_RIGHT) joy[c] &= (uint8_t)~2;
        if (d & GP_DOWN) joy[c] &= (uint8_t)~4;
        if (d & GP_LEFT) joy[c] &= (uint8_t)~8;
        if (b & GP_SOUTH) fire[c] &= (uint8_t)~1;
        if (b & GP_EAST) fire[c] &= (uint8_t)~2;
        if ((key[c] & 0x0F) != 0x0F) continue;          // the console's keypad goes first
        for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
            if (b & KEYS[i].button) {
                key[c] = key_lines(KEYS[i].key);
                break;
            }
    }
}

// ---- picking ----------------------------------------------------------------------------
static uint8_t last_joy = 0xFF, last_fire = 0x00;   // (fire held at the start: not a press until let go)
static int repeat;

// a frame of the list: the stick moves, fire picks. Returns the game picked, or -1.
static int pick_step(uint8_t joy, uint8_t fire) {
    const uint8_t held = (uint8_t)~joy & 0x0F, was = (uint8_t)~last_joy & 0x0F;
    int step = 0;
    if (held != was) repeat = 0;
    const bool go = held && (held != was || (++repeat > 20 && repeat % 4 == 0));
    if (go) {
        if (held & 1) step = -1;            // up
        if (held & 4) step = 1;             // down
        if (held & 8) step = -LIST_ROWS;    // left: a page
        if (held & 2) step = LIST_ROWS;     // right
    }
    const bool pressed = (fire & 3) != 3 && (last_fire & 3) == 3;
    last_joy = joy;
    last_fire = fire;
    if (!ngames) return -1;
    sel += step;
    if (sel < 0) sel = 0;
    if (sel >= ngames) sel = ngames - 1;
    if (sel < top) top = sel;
    if (sel >= top + LIST_ROWS) top = sel - LIST_ROWS + 1;
    return pressed ? sel : -1;
}

// ---- the sprite turns, switched while a game runs ------------------------------------------------
// Both fire buttons and # held on either controller for a second (60
// frames) switch them; all of it let go before the next switch. (The way
// back to the menu is both fire buttons and *, held 2 seconds.) While
// both fire buttons are held the game gets no key, so neither # nor *
// reaches it.
static int combo_held;

static void turns_combo(uint8_t joy, uint8_t fire, uint8_t key, uint8_t joy2, uint8_t fire2, uint8_t key2) {
    (void)joy;
    (void)joy2;
    const bool on = ((fire & 3) == 0 && cvin_decode_key(key) == CVIN_HASH) ||
                    ((fire2 & 3) == 0 && cvin_decode_key(key2) == CVIN_HASH);
    if (!on) {
        combo_held = 0;
        return;
    }
    if (combo_held < 0 || ++combo_held < 60) return;
    combo_held = -1;                        // until it's let go
    sprite_turns = !sprite_turns;
    set_dirty = true;
    set_changed = cvf_frames();
}

// ---- the note while a game runs ---------------------------------------------------------------
static uint32_t run_frames, late_base, slow_us, slow_window;

static void leave_run_note(void) {
    // lists the console ran twice: frames it started, less the lists made (one may be waiting)
    const uint32_t started = cvf_frames() - late_base;
    const uint32_t late = started > run_frames + 1 ? started - run_frames - 1 : 0;
    note("%.12s %luL %lu.%lums%s%s", game_name, (unsigned long)late, (unsigned long)(slow_us / 1000),
         (unsigned long)(slow_us / 100 % 10), cv.used ? " SGM" : "", sprite_turns ? "" : " 4spr");
}

// ---- the start, and the loop ------------------------------------------------------------------
enum { ST_LIST, ST_LOAD, ST_RUN, ST_STOP };

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    note("virtualSGM");
    tms_reset(&cv.vdp);
    mirror_reset(&mirror);
    mirror.start_t = 660;                   // the kernel reads controller 2 first (CONTROLLER2)
    scr_start(&cv.vdp);
    draw_message("Reading the card...", "");
    scr_show(&cv.vdp);
    psram_ok = cvpsram_init();
    cvusb_start();                          // USB pads, through a powered hub

    // The card, the BIOS, and the game: the file the menu opened us with,
    // or the list of HOME's.
    const cvl_t *launch = cvf_launch();
    const bool launched = launch && launch->path[0];
    int state = ST_LIST;
    if (launched) {
        set_game_name(launch->path);
        card_ok = cvsd_open_launched(&fs, launch, true, &game) == FS_OK;
    } else {
        card_ok = (cvsd_resume() || cvsd_init()) && fs_mount(&fs, cvsd_read) == FS_OK;
        if (card_ok) fs_set_writer(&fs, cvsd_write);
    }
    cvf_task(time_us_32());
    if (card_ok) {
        settings_start();
        cvf_on_exit(settings_write);
        cvf_task(time_us_32());
        bios_ok = load_bios();              // (this leaves the file system on the BIOS: the game is opened again)
    }
    if (!card_ok) note("virtualSGM: card didn't start");
    else if (bios_wrong) note("virtualSGM: that isn't the BIOS");
    else if (!bios_ok) note("Need " BIOS_PATH ": fw 1.9+");
    if (launched) {
        state = card_ok && bios_ok ? ST_LOAD : ST_STOP;
        if (state == ST_STOP) draw_list();
    } else {
        if (card_ok && bios_ok) {
            scan_games();
            if (!ngames) note("virtualSGM: no games in " HOME);
        }
        draw_list();
    }
    scr_show(&cv.vdp);

    bool pending = false;
    uint32_t seen = cvf_frames();
    for (;;) {
        cvf_task(time_us_32());
        cvusb_task();
        // never drop a list: the mirror already counts on it
        if (pending && cvf_publish(list, list_len)) pending = false;

        if (state == ST_LOAD && !pending) {
            // the game into SRAM, or a MegaCart into the PSRAM; the screen stands still meanwhile
            const char *err = NULL;
            const uint32_t size = (uint32_t)game.size;
            const bool big = size > sizeof rom32;
            if (size == 0) err = "The file is empty.";
            else if (size > CV_ROM_MAX) err = "It's bigger than 1 MB, a MegaCart's most.";
            else if (big && !psram_ok) err = "A MegaCart needs the PSRAM, which didn't start.";
            else if (fs_open(&fs, &game) != FS_OK || !read_file(rom32, size, big)) err = "The card didn't read it.";
            if (err) {
                draw_message(err, "Press RESET for the menu.");
                scr_show(&cv.vdp);
                note("virtualSGM: can't load %s", game_name);   // (cut at 32)
                state = ST_STOP;
            } else {
                cv_power(bios, big ? CVPSRAM_CACHED : rom32, size, rom32);
                note("%.12s", game_name);
                state = ST_RUN;
                run_frames = 0;
                late_base = cvf_frames();
                seen = cvf_frames();
            }
            continue;
        }

        if (pending || cvf_frames() == seen) continue;
        seen = cvf_frames();                // a TV frame has started: the list for the next
        uint8_t joy[2], fire[2], key[2];
        cvf_input(&joy[0], &fire[0], &key[0]);  // as the console read them at this frame's start
        cvf_input2(&joy[1], &fire[1], &key[1]);
        pads_in(joy, fire, key);

        if (state == ST_RUN) {
            turns_combo(joy[0], fire[0], key[0], joy[1], fire[1], key[1]);
            if (set_dirty && cvf_frames() - set_changed > 60) settings_write();
            const uint32_t t0 = time_us_32();
            // with both fire buttons held, the keypad is the cart's (the sprite turns'
            // switch, the way back to the menu): the game doesn't see it
            cv_pad(0, joy[0], fire[0], (fire[0] & 3) ? key[0] : 0x0F);
            cv_pad(1, joy[1], fire[1], (fire[1] & 3) ? key[1] : 0x0F);
            cv_frame();
            uint8_t psg[AY2SN_OUT_MAX];
            const int n = cv_sound(psg);
            mirror.sprite_turns = sprite_turns;
            list_len = mirror_frame(&mirror, &cv.vdp, psg, n, list);
            const uint32_t us = time_us_32() - t0;
            if (us > slow_window) slow_window = us;
            if (++run_frames % 60 == 0) {   // the note once a second: the slowest frame of the second
                slow_us = slow_window;
                slow_window = 0;
                leave_run_note();
            }
        } else {
            if (state == ST_LIST) {
                const int pick = card_ok && bios_ok ? pick_step(joy[0] & joy[1], fire[0] & fire[1]) : -1;
                if (pick >= 0) {
                    memset(&game, 0, sizeof game);
                    snprintf(game.name, sizeof game.name, "%s", games[pick].name);
                    game.size = games[pick].size;
                    game.first_clus = games[pick].clus;
                    game.contig = games[pick].contig;
                    set_game_name(games[pick].name);
                    message = "Loading...";
                    state = ST_LOAD;
                }
                draw_list();
                scr_show(&cv.vdp);
            }
            mirror.sprite_turns = false;
            list_len = mirror_frame(&mirror, &cv.vdp, SILENCE, sizeof SILENCE, list);
        }
        pending = !cvf_publish(list, list_len);
    }
}
