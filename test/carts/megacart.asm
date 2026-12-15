; test/carts/megacart.asm -- the fixed bank of a test MegaCart, made by
; test/carts/mkmega.py (which also makes the other banks and the font and
; checksum includes). The cart is NBANKS banks of 16K; this is the last,
; which a MegaCart keeps at 8000-BFFF.
;
; It picks each bank in turn by reading SEL_BASE + its number (FFC0 up to
; 64 banks; with more, the top NBANKS addresses: FF80 for 128, FF00 for
; 256), calls the code at C100 in it (which returns the bank's number), and
; adds up bytes of C000 to SUM_END (every 4th, or every 16th past 32
; banks), then shows a line for the bank: its number, the number its code
; returned and the sum, and OK if both are right. A tone for each bank, a
; sprite moving, and the frames, passes and errors at the bottom.
; Six more sprites stand on one line, two more than the console shows, for
; the plugin's sprite turns.
; Every pass over the banks it also checks that reading SEL_BASE - 1 picks
; nothing. Each bank's sum is in the table at the fixed bank's SUM_END,
; which the sums leave out, so this bank's own sum doesn't depend on it.
;
; No NMI: the video chip's interrupt is left off, and the program waits for
; F itself before writing to the video chip.
;
; For the tests that can't see the screen, it also says how it went with
; the sound chip: after each pass over the banks with no errors so far,
; tone 1 at attenuation 3 (B3); once something is wrong, the noise at full
; volume (F0) instead.

    IF NBANKS > 64
SEL_BASE    equ 10000h - NBANKS ; (NBANKS a power of 2)
    ELSE
SEL_BASE    equ 0FFC0h
    ENDIF
    IF NBANKS > 32
SUM_END     equ 0FE00h          ; room for the table: a word a bank, 512 bytes for 256
SUM_STEP    equ 16
    ELSE
SUM_END     equ 0FFC0h
SUM_STEP    equ 4
    ENDIF

VDP_DATA    equ 0BEh
VDP_CTRL    equ 0BFh
PSG         equ 0FFh

NAMES       equ 1800h       ; R2 06
COLOURS     equ 2000h       ; R3 80
PATTERNS    equ 0000h       ; R4 00
SPRITES     equ 1B00h       ; R5 36
SPR_PATS    equ 3800h       ; R6 07

frames      equ 7000h       ; 2 bytes
bank        equ 7002h
spr_x       equ 7003h
errors      equ 7004h       ; 2 bytes: banks found wrong so far
sum         equ 7006h       ; 2 bytes
got         equ 7008h       ; what the bank's code returned
passes      equ 7009h

    org 8000h
    db 55h, 0AAh            ; no title screen
    dw 0, 0, 0, 0
    dw start
    jp no_int               ; 800C RST 8
    jp no_int               ; 800F
    jp no_int               ; 8012
    jp no_int               ; 8015
    jp no_int               ; 8018
    jp no_int               ; 801B
    jp no_int               ; 801E RST 38 / INT
    jp nmi                  ; 8021 NMI (never: the chip's interrupt is off)
no_int:
    ei
    reti
nmi:
    retn

    ds 8100h - $, 0
bank_id:                    ; C100 when this bank is picked there too
    ld a, NBANKS - 1
    ret

start:
    di
    ld sp, 7400h
    im 1
    ld a, 9Fh               ; the sound chip comes on loud (the BIOS quiets it; a stand-in may not)
    out (PSG), a
    ld a, 0BFh
    out (PSG), a
    ld a, 0DFh
    out (PSG), a
    ld a, 0FFh
    out (PSG), a
    ld hl, regs             ; the video chip's registers
    ld b, 8
    ld c, 80h
.reg:
    ld a, (hl)
    out (VDP_CTRL), a
    ld a, c
    out (VDP_CTRL), a
    inc hl
    inc c
    djnz .reg
    ld hl, 0                ; clear the video RAM
    call vram_addr
    ld bc, 4000h
.clr:
    xor a
    out (VDP_DATA), a
    dec bc
    ld a, b
    or c
    jr nz, .clr
    ld hl, PATTERNS + 32 * 8    ; the font, characters 32-95
    call vram_addr
    ld hl, font
    ld bc, 64 * 8
.font:
    ld a, (hl)
    out (VDP_DATA), a
    inc hl
    dec bc
    ld a, b
    or c
    jr nz, .font
    ld hl, COLOURS          ; white on dark blue, all 32 groups
    call vram_addr
    ld b, 32
.col:
    ld a, 0F4h
    out (VDP_DATA), a
    djnz .col
    ld hl, SPR_PATS         ; sprite 0's pattern: a box
    call vram_addr
    ld hl, box
    ld b, 8
.spr:
    ld a, (hl)
    out (VDP_DATA), a
    inc hl
    djnz .spr
    ld hl, NAMES            ; the title
    call vram_addr
    ld hl, title
    call print
    xor a
    ld (frames), a
    ld (frames + 1), a
    ld (spr_x), a
    ld (errors), a
    ld (errors + 1), a
    ld (passes), a
    ld a, 0C0h              ; the screen on, 16K, sprites 8x8, no interrupt
    out (VDP_CTRL), a
    ld a, 81h
    out (VDP_CTRL), a

loop:
    xor a
.bank:
    ld (bank), a
    call test_bank
    call wait_f
    call show_bank
    call tick
    ld a, (bank)
    inc a
    cp NBANKS & 0FFh        ; (256: A is back to 0)
    jr nz, .bank
    ; reading the address under the selects must pick nothing: the last bank picked stays
    ld a, (SEL_BASE - 1)
    call 0C100h
    cp NBANKS - 1
    jr z, .same
    ld hl, (errors)
    inc hl
    ld (errors), hl
.same:
    ld hl, passes
    inc (hl)
    ld hl, (errors)
    ld a, h
    or l
    ld a, 0B3h              ; all well: tone 1 on
    jr z, .say
    ld a, 0F0h              ; not: the noise, loud
.say:
    out (PSG), a
    jp loop

; pick bank A, call its code, add up every SUM_STEP'th byte of C000 to SUM_END
test_bank:
    ld l, a
    ld h, 0
    ld de, SEL_BASE
    add hl, de
    ld a, (hl)              ; the read picks the bank
    call 0C100h
    ld (got), a
    ld hl, 0C000h
    ld de, 0
    ld bc, (SUM_END - 0C000h) / SUM_STEP
.add:
    ld a, (hl)
    add a, e
    ld e, a
    jr nc, .nc
    inc d
.nc:
    ld a, l
    add a, SUM_STEP
    ld l, a
    jr nc, .nh
    inc h
.nh:
    dec bc
    ld a, b
    or c
    jr nz, .add
    ld (sum), de
    ld a, (bank)            ; right?
    ld hl, got
    cp (hl)
    jr nz, .bad
    ld l, a
    ld h, 0
    add hl, hl              ; (a word a bank: 16 bits, for 128 banks and more)
    ld de, sums
    add hl, de
    ld e, (hl)
    inc hl
    ld d, (hl)
    ld hl, (sum)
    or a
    sbc hl, de
    ret z
.bad:
    ld hl, (errors)
    inc hl
    ld (errors), hl
    ret

wait_f:                     ; until the video chip's F (the frame's end), then clear it
    in a, (VDP_CTRL)
.w:
    in a, (VDP_CTRL)
    rlca
    jr nc, .w
    ret

; the bank's line: row 2 + bank % 20, column 16 * (bank % 40 / 20): "NN NN SSSS OK"
show_bank:
    ld a, (bank)
.mod40:
    cp 40
    jr c, .lt40
    sub 40
    jr .mod40
.lt40:
    ld c, 0
.div:
    cp 20
    jr c, .row
    sub 20
    ld c, 16
    jr .div
.row:
    add a, 2
    ld l, a
    ld h, 0
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ld b, 0
    add hl, bc
    ld de, NAMES
    add hl, de
    call vram_addr
    ld a, (bank)
    call hex8
    ld a, ' '
    out (VDP_DATA), a
    ld a, (got)
    call hex8
    ld a, ' '
    out (VDP_DATA), a
    ld a, (sum + 1)
    call hex8
    ld a, (sum)
    call hex8
    ld a, ' '
    out (VDP_DATA), a
    ld a, (bank)
    ld hl, got
    cp (hl)
    jr nz, .no
    ld l, a
    ld h, 0
    add hl, hl              ; (a word a bank: 16 bits, for 128 banks and more)
    ld de, sums
    add hl, de
    ld e, (hl)
    inc hl
    ld d, (hl)
    ld hl, (sum)
    or a
    sbc hl, de
    jr nz, .no
    ld a, 'O'
    out (VDP_DATA), a
    ld a, 'K'
    out (VDP_DATA), a
    ret
.no:
    ld a, 'N'
    out (VDP_DATA), a
    ld a, 'O'
    out (VDP_DATA), a
    ret

; the frame count, the passes and the errors on row 23; the sprite; a tone
tick:
    ld hl, (frames)
    inc hl
    ld (frames), hl
    ld hl, NAMES + 23 * 32
    call vram_addr
    ld a, (frames + 1)
    call hex8
    ld a, (frames)
    call hex8
    ld a, ' '
    out (VDP_DATA), a
    ld a, (passes)
    call hex8
    ld a, ' '
    out (VDP_DATA), a
    ld a, (errors + 1)
    call hex8
    ld a, (errors)
    call hex8
    ld hl, SPRITES
    call vram_addr
    ld a, 168               ; y
    out (VDP_DATA), a
    ld a, (spr_x)
    add a, 3
    ld (spr_x), a
    out (VDP_DATA), a
    xor a                   ; pattern 0
    out (VDP_DATA), a
    ld a, 0Bh               ; light yellow
    out (VDP_DATA), a
    ld hl, crowd            ; 6 more on one line, still: the console shows 4 of them
    ld b, 6 * 4
.crowd:
    ld a, (hl)
    out (VDP_DATA), a
    inc hl
    djnz .crowd
    ld a, 0D0h              ; the end of the table
    out (VDP_DATA), a
    ld a, (bank)            ; tone 0: a note for the bank, at half volume
    add a, a
    add a, a
    add a, 40h
    ld b, a
    and 0Fh
    or 80h
    out (PSG), a
    ld a, b
    rrca
    rrca
    rrca
    rrca
    and 0Fh
    or 2
    out (PSG), a
    ld a, 94h
    out (PSG), a
    ret

vram_addr:                  ; write at HL
    ld a, l
    out (VDP_CTRL), a
    ld a, h
    or 40h
    out (VDP_CTRL), a
    ret

print:                      ; the string at HL, to the 0
    ld a, (hl)
    or a
    ret z
    out (VDP_DATA), a
    inc hl
    jr print

hex8:                       ; A as two hex digits
    push af
    rrca
    rrca
    rrca
    rrca
    call .digit
    pop af
.digit:
    and 0Fh
    add a, '0'
    cp '9' + 1
    jr c, .out
    add a, 7
.out:
    out (VDP_DATA), a
    ret

regs:
    db 00h, 80h, NAMES / 400h, COLOURS / 40h, PATTERNS / 800h, SPRITES / 80h, SPR_PATS / 800h, 04h
title:
    db "MEGACART TEST", 0
box:
    db 0FFh, 81h, 81h, 81h, 81h, 81h, 81h, 0FFh
crowd:                      ; y, x, pattern 0, colour: six boxes on line 177
    db 176, 120, 0, 2
    db 176, 140, 0, 3
    db 176, 160, 0, 6
    db 176, 180, 0, 7
    db 176, 200, 0, 9
    db 176, 220, 0, 13

font:
    include "font.inc"      ; the SDK's font8, characters 32-95

    ds 8000h + (SUM_END - 0C000h) - $, 0FFh
sums:
    include "sums.inc"      ; each bank's sum, a word each
    ds 0C000h - $, 0FFh
