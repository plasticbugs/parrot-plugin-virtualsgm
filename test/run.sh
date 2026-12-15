#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [example ...]      default: the template's plugin and every example
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# tools/mkcard.sh (hdiutil on a Mac), macOS's own fsck and a mount afterwards.
# On Linux, with dosfstools and mtools, the FAT16 and FAT32 cards in an MBR
# (the ones tools/new-plugin.py's tests make) work too: fsck.fat checks
# them and mtools reads the save. exFAT and GPT images need a Mac, and are
# skipped elsewhere. NO_HDIUTIL=1 takes the Linux way on a Mac.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
# a name that isn't a test here would run nothing and pass: say so instead
names=$(sed -n 's/^if wanted \([A-Za-z0-9_-]*\);.*/\1/p' "$0" | sort -u)
for want in "$@"; do
    printf '%s\n' "$names" | grep -qx -- "$want" || {
        echo "test/run.sh: no test called \"$want\". The tests:" $names >&2
        exit 2
    }
done
nl='
'
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
. "$kit/tools/mame/bios.sh"
if [ $have_mame = 1 ] && ! bios_check; then
    have_mame=0
    echo "(no MAME step, so the lists aren't played to the real kernel:"
    printf '%s\n' "$bios_why" | sed 's/^/  /'
    echo "  docs/testing.md has more.)"
fi

# run NAME DIR [build options] [patterns] -- with PC_* in the environment;
# then the log must match each pattern (grep -E), and must not match a
# pattern that starts with ! ('!psg.* F0': no such line). The build options come
# first, as test/host/build.sh and sim/run.sh take them, for a plugin with
# sources outside DIR: --src PATTERN, --vendor PATTERN (someone else's
# code: no UBSan, no warnings), --include DIR, --define NAME[=V]. (sh keeps
# a function's PC_*=... after it returns: they are cleared, so one run's
# script isn't the next's.)
# A frame plugin whose lists run back to back says so in its CMakeLists.txt
# (parrotcart_frames(TARGET BACK_TO_BACK)), or PC_BACK_TO_BACK=1 here: the
# model and the MAME step then check that the console goes straight from
# one list into the next, instead of failing lists longer than a frame.
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
}
run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    # the build's options, a line each (so a value keeps its spaces), and no globbing until build.sh
    bopts=
    while [ $# -gt 1 ]; do
        case "$1" in --src|--vendor|--include|--define) bopts="$bopts$1$nl$2$nl"; shift 2 ;; *) break ;; esac
    done
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    set -f; IFS=$nl
    # shellcheck disable=SC2086
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" $bopts 2>"$o/build.log"; then built=0; else built=1; fi
    set +f; IFS=' 	'"$nl"
    if [ $built = 0 ]; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    PC_OUT=$o "$o/run" || status=1
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
    log_check "$o/log.txt" "$@" || status=1
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 120 >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
            if grep -q 'lists back to back' "$o/mame.log"; then
                if grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                    echo "  MAME: $(grep -o '[0-9]* lists back to back' "$o/mame.log"), none followed by a wait"
                else echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1; fi
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

# log_check LOG PATTERN... -- LOG must match each pattern (grep -E), and
# not one that starts with !; 1 if it doesn't, saying why
log_check() (
    log=$1; shift
    ok=0
    for want in "$@"; do
        case $want in
        !*) ! grep -Eq -- "${want#!}" "$log" ||
                { echo "  FAIL: $log has: ${want#!}"; grep -E -- "${want#!}" "$log" | head -3 | sed 's/^/    /'; ok=1; } ;;
        *) grep -Eq -- "$want" "$log" || { echo "  FAIL: nothing in $log matches: $want"; ok=1; } ;;
        esac
    done
    exit $ok
)

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY="$*"

# The card helpers leave the caller's variables alone: each runs in a
# subshell, ( ... ), so the names it uses are its own, and a check that
# fails sets status=1 through its exit code.

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders and files if asked:
#   card SPEC [/FOLDER ...] [FILE=/PATH ...]
# a FILE=/PATH copies FILE (on this computer) to /PATH on the card, making
# its folders: card "MS-DOS FAT32:MBRSPUD:game" "$out/game.rom=/GAMES/Game one.rom".
# FILESYSTEM and LAYOUT are hdiutil's names; tools/mkcard.sh makes it (a
# plugin's own cards too: it gives the volume a name, which hdiutil needs
# when the folder's name is longer than 11 characters)
card() (
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do
        case $d in
        *=/*) src=${d%%=/*}; dst=/${d#*=/}     # (first: FILE is often a full path)
            [ -f "$src" ] || { echo "  FAIL: card: no file $src"; exit 1; }
            mkdir -p "$tree$(dirname "$dst")"; cp "$src" "$tree$dst" ;;
        /*) mkdir -p "$tree$d" ;;
        *) echo "  FAIL: card: $d is neither /FOLDER nor FILE=/PATH"; exit 1 ;;
        esac
    done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
)

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# without hdiutil (Linux): the first partition's byte offset in an MBR image
part_offset() { python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(512); print(struct.unpack_from("<I", d, 454)[0] * 512 if d[510:512] == b"\x55\xaa" else 0)' "$1"; }
# (NO_HDIUTIL=1: the Linux way on a Mac too, with Homebrew's dosfstools
# and mtools)
have_hdiutil=0
[ -n "${NO_HDIUTIL:-}" ] || ! command -v hdiutil >/dev/null 2>&1 || have_hdiutil=1
# a card spec only a Mac can make (exFAT, or GPT): say so, and skip it
mac_only() {
    [ $have_hdiutil = 0 ] || return 1
    case $1 in ExFAT:*|*:GPT*) echo "  (skipped on this computer: $1 needs a Mac's hdiutil)"; return 0 ;; esac
    return 1
}

# macOS's opinion of an image the plugin wrote to: fsck (card_fsck NAME FS,
# FS as hdiutil names it: "MS-DOS FAT32", ExFAT)
card_fsck() { fsck_card "$@" || status=1; }
fsck_card() (
    cname=$1; fs=$2
    img=$out/card-$cname.cdr
    if [ $have_hdiutil = 0 ]; then
        # (Linux: fsck.fat on a copy of the partition, as it takes no offset)
        case $fs in ExFAT) echo "  FAIL: an exFAT card needs a Mac's hdiutil"; exit 1 ;; esac
        command -v fsck.fat >/dev/null 2>&1 || { echo "  FAIL: no fsck.fat: install dosfstools (and mtools)"; exit 1; }
        off=$(part_offset "$img")
        dd if="$img" of="$out/fsck-$cname.part" bs=512 skip=$((off / 512)) 2>/dev/null
        fsck_ok=1
        fsck.fat -n "$out/fsck-$cname.part" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck.fat"; fsck_ok=0; }
        rm -f "$out/fsck-$cname.part"
        [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  fsck.fat: clean"
        [ $fsck_ok = 1 ]
        exit
    fi
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    fsck_ok=1
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; fsck_ok=0; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; fsck_ok=0; } ;; esac
    detach "$whole"
    [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  macOS: fsck clean"
    [ $fsck_ok = 1 ]
)

# card_fsck, then the save file's bytes: 512 of them, starting with MAGIC,
# a run count at byte 8 (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]:
# /SDCARD.SAV and PCSAVE1)
card_check() { check_card "$@" || status=1; }
check_card() (
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    ok=1
    fsck_card "$cname" "$fs" quiet || ok=0
    img=$out/card-$cname.cdr
    mnt=$out/mnt-$cname
    mkdir -p "$mnt"
    if [ $have_hdiutil = 1 ]; then
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        file=$mnt$save
    else
        # (Linux: mtools copies the save out, the partition at its byte offset)
        file=$out/save-$cname.bin
        rm -f "$file"
        MTOOLS_SKIP_CHECK=1 mcopy -n -i "$img@@$(part_offset "$img")" "::$save" "$file" 2>/dev/null || true
    fi
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$file" "$magic" 2>&1) || true
    [ $have_hdiutil = 0 ] || detach "$mnt"
    if [ "$got" = "512 $magic $runs" ]; then echo "  $([ $have_hdiutil = 1 ] && echo macOS || echo fsck.fat): fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the card: $got (wanted run $runs)"; ok=0; fi
    [ $ok = 1 ]
)

# test/b2b, made wrong on purpose: the model must fail it with PATTERN
# (b2b_fails NAME LIST_T BLANK_WRITES PATTERN [K]: K, its sound as 100
# writes of K bytes), and MAME see the gaps
b2b_fails() {
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$1"
    "$kit/test/host/build.sh" "$kit/test/b2b" "$o/run" 2>"$o/build.log" || { echo "  the Mac build FAILED"; status=1; return 0; }
    if PC_OUT=$o PC_END=500 PC_BACK_TO_BACK=1 PC_B2B_T=$2 PC_B2B_VB=$3 PC_B2B_PSG=${5:-0} "$o/run" >"$o/out.txt"; then
        echo "  FAIL: the model passed it"; status=1
    elif grep -q "$4" "$o/out.txt"; then
        echo "  the model fails it, as it should: $(grep -o "$4" "$o/out.txt" | head -1)"
    else
        echo "  FAIL: the model failed it for something else:"; head -3 "$o/out.txt" | sed 's/^/    /'; status=1
    fi
    if [ $have_mame = 1 ] && [ "$3" = 0 ]; then
        "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 60 >"$o/mame.log" 2>&1 || true
        if grep -q ' [1-9][0-9]* of them followed by a wait' "$o/mame.log"; then
            echo "  MAME: $(grep -o '[0-9]* of them followed by a wait' "$o/mame.log")"
        else echo "  FAIL in MAME: no wait seen"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). After a
# run's folder, add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C').
#
# The machine itself is checked against MAME by test/cv/compare.sh, with
# your own games. These run the plugin as the cart does: the card, the list
# of games, a MegaCart from the PSRAM, the switch for the sprites. The test
# MegaCart and a stand-in BIOS for it come from test/carts/mkmega.py
# (sjasmplus assembles the cart), so the sgm-* tests need no BIOS or game
# of yours. The cart makes tone 1 (B3) after each good pass over its banks,
# and the noise loud (F0) if a bank reads wrong. sgm-games plays your own
# games too, given the ColecoVision BIOS (CV_BIOS, or coleco.zip in
# MAME_ROMPATH: bios_extract finds it by its CRC) and a folder of them
# (SGM_GAMES=folder of .rom and .col files). The cards are made in $out: never put a BIOS or a game in the
# repository.

# the test MegaCarts and the stand-in BIOS, again when their source changes
sgm_carts() {
    [ "$out/mega4m.rom" -nt "$kit/test/carts/megacart.asm" ] && [ "$out/mega4m.rom" -nt "$kit/test/carts/mkmega.py" ] && return 0
    command -v sjasmplus >/dev/null 2>&1 || { echo "  (no sjasmplus: the test MegaCart can't be made)"; return 1; }
    python3 -I "$kit/test/carts/mkmega.py" "$out/mega128.rom" --bios "$out/standin.rom" >/dev/null &&
        python3 -I "$kit/test/carts/mkmega.py" "$out/mega512.rom" --banks 32 >/dev/null &&
        python3 -I "$kit/test/carts/mkmega.py" "$out/mega4m.rom" --banks 256 >/dev/null
}
sgm_fat32="MS-DOS FAT32:MBRSPUD"

if wanted sgm-nobios; then
    card "$sgm_fat32:nobios" /SGM
    PC_CARD=$out/card-nobios.cdr PC_END=3000 \
        run sgm-nobios "$kit/src" 'note "Need /BIOS/COLECO.ROM: fw 1.9\+"' 'back to the menu'
fi
if wanted sgm-mega; then
    # opened as the menu opens a .sgm: 128K from the PSRAM, then the sprites
    # switched off with both fire buttons and # (held 1.5 s), which the card keeps
    if sgm_carts; then
        card "$sgm_fat32:mega" "$out/standin.rom=/BIOS/COLECO.ROM" "$out/mega128.rom=/SGM/MEGA128.SGM"
        PC_CARD=$out/card-mega.cdr PC_OPEN=/SGM/MEGA128.SGM PC_END=9000 \
            PC_SCRIPT="4000:joy=fire+fire2 4000:key=# 5500:joy= 5500:key=" \
            run sgm-mega "$kit/src" 'note "MEGA128 [0-9]+L' 'psg.* B3' '!psg.* F0' 'note "MEGA128 .* 4spr"' 'back to the menu'
        card_check mega "MS-DOS FAT32" 0 /SGM/SGM.SAV SGMSET01
    fi
fi
if wanted sgm-mega512; then
    if sgm_carts; then
        card "$sgm_fat32:mega512" "$out/standin.rom=/BIOS/COLECO.ROM" "$out/mega512.rom=/SGM/MEGA512.SGM"
        PC_CARD=$out/card-mega512.cdr PC_OPEN=/SGM/MEGA512.SGM PC_END=12000 \
            run sgm-mega512 "$kit/src" 'note "MEGA512 [0-9]+L' 'psg.* B3' '!psg.* F0' 'back to the menu'
        PC_CARD=$out/card-mega512.cdr PC_OPEN=/SGM/MEGA512.SGM PC_NO_PSRAM=1 PC_END=3000 \
            run sgm-nopsram "$kit/src" "note \"virtualSGM: can't load MEGA512\"" 'back to the menu'
    fi
fi
if wanted sgm-mega4m; then
    # 4 MB, 256 banks picked at FF00-FFFF, from the PSRAM: a whole pass with
    # every bank right. Then a file 16K over 4 MB, which the plugin refuses
    if sgm_carts; then
        python3 -I -c 'import sys; open(sys.argv[2], "wb").write(open(sys.argv[1], "rb").read() + bytes(0x4000))' \
            "$out/mega4m.rom" "$out/toobig.rom"
        card "$sgm_fat32:mega4m" "$out/standin.rom=/BIOS/COLECO.ROM" "$out/mega4m.rom=/SGM/MEGA4M.ROM" \
            "$out/toobig.rom=/SGM/TOOBIG.ROM"
        PC_CARD=$out/card-mega4m.cdr PC_OPEN=/SGM/MEGA4M.ROM PC_END=20000 \
            run sgm-mega4m "$kit/src" 'note "MEGA4M [0-9]+L' 'psg.* B3' '!psg.* F0' 'back to the menu'
        PC_CARD=$out/card-mega4m.cdr PC_OPEN=/SGM/TOOBIG.ROM PC_END=3000 \
            run sgm-toobig "$kit/src" "note \"virtualSGM: can't load TOOBIG\"" 'back to the menu'
    fi
fi
if wanted sgm-list; then
    # started from Apps: the list of /SGM ("Mega 512K.rom" first, as a space
    # sorts before a digit), down one, fire; then both fire buttons and * for the menu
    if sgm_carts; then
        printf 'not a game\n' > "$out/notes.txt"
        card "$sgm_fat32:list" "$out/standin.rom=/BIOS/COLECO.ROM" "$out/mega128.rom=/SGM/MEGA128.SGM" \
            "$out/mega512.rom=/SGM/Mega 512K.rom" "$out/notes.txt=/SGM/NOTES.TXT" "$out/mega128.rom=/OTHER/ELSEWHERE.SGM"
        PC_CARD=$out/card-list.cdr PC_END=12000 \
            PC_SCRIPT="2500:snap=list 3000:joy=down 3150:joy= 3500:joy=fire 3650:joy= 8000:joy=fire+fire2 8000:key=*" \
            run sgm-list "$kit/src" 'note "MEGA128 [0-9]+L' 'psg.* B3' '!psg.* F0' 'the controllers: back to the menu'
        card_check list "MS-DOS FAT32" 1 /SGM/SGM.SAV SGMSET01
    fi
fi
if wanted sgm-pad; then
    # a USB pad as controller 1: the list's down and B, then B, A and Y (both
    # fire buttons and #) held 1.5 s for the sprite turns, and Select and
    # Start held for the menu
    if sgm_carts; then
        card "$sgm_fat32:pad" "$out/standin.rom=/BIOS/COLECO.ROM" "$out/mega128.rom=/SGM/MEGA128.SGM" \
            "$out/mega512.rom=/SGM/Mega 512K.rom"
        PC_CARD=$out/card-pad.cdr PC_END=12000 \
            PC_SCRIPT="0:padkind=hid 0:pad= 2500:snap=list 3000:pad=down 3150:pad= 3500:pad=south 3650:pad= 6000:pad=south+east+west 7500:pad= 9000:pad=minus+plus" \
            run sgm-pad "$kit/src" 'note "MEGA128 [0-9]+L.* 4spr"' 'psg.* B3' '!psg.* F0' 'a USB pad.s Select and Start|the controllers: back to the menu'
        card_check pad "MS-DOS FAT32" 0 /SGM/SGM.SAV SGMSET01
    fi
fi
if wanted sgm-games; then
    # your games, each opened as the menu opens a file, for 30 seconds with the
    # inputs of test/cv/play.txt's first half minute; the MAME step checks the
    # last picture
    if [ -z "${SGM_GAMES:-}" ] || [ ! -d "$SGM_GAMES" ]; then
        echo "sgm-games"; echo "  (skipped: SGM_GAMES isn't a folder of games)"
    elif ! bios_extract "$out/coleco.rom" 2>/dev/null; then
        echo "sgm-games"; echo "  (skipped: no BIOS: set CV_BIOS, or MAME_ROMPATH to the folder with coleco.zip)"
    else
        k=0
        for g in "$SGM_GAMES"/*.rom "$SGM_GAMES"/*.col; do
            [ -f "$g" ] || continue
            k=$((k + 1))
            base=$(basename "$g"); stem=${base%.*}
            echo "($base)"
            card "$sgm_fat32:game$k" "$out/coleco.rom=/BIOS/COLECO.ROM" "$g=/SGM/$base"
            PC_CARD=$out/card-game$k.cdr PC_OPEN="/SGM/$base" PC_END=30000 \
                PC_SCRIPT="2000:key=1 2000:joy=fire 3000:key= 3000:joy= 12000:joy=fire2 12100:joy= 15000:joy=right 15500:joy=left+fire 16000:joy= 20000:joy=up 20500:joy=down+fire 21000:joy=" \
                run "sgm-game$k" "$kit/src" "note \"$(printf '%s' "$stem" | sed 's/ [[(].*//' | cut -c1-12 | sed 's/[][().*+?^$|\\]/\\&/g') [0-9]+L" 'back to the menu'
        done
        [ $k -gt 0 ] || { echo "sgm-games"; echo "  (skipped: no .rom or .col files in $SGM_GAMES)"; }
    fi
fi
# The BIOS where the menu found it (firmware 1.11, PC_NEED0): a file that
# isn't the BIOS (8K of made-up bytes) is said to the menu (cvsd_need_bad),
# which asks for another next time
if wanted sgm-wrong; then
    python3 -I -c 'import sys; open(sys.argv[1], "wb").write(bytes((i * 37 + 11) & 255 for i in range(8192)))' "$out/notbios.rom"
    card "$sgm_fat32:wrong" /SGM "$out/notbios.rom=/MAME/bios/coleco.rom"
    PC_CARD=$out/card-wrong.cdr PC_NEED0=/MAME/bios/coleco.rom PC_END=3000 \
        run sgm-wrong "$kit/src" "note \"virtualSGM: that isn't the BIOS\"" 'cvsd_need_bad\(0\): /MAME/bios/coleco.rom' 'back to the menu'
fi
# and the ColecoVision BIOS itself there (CV_BIOS, or coleco.zip in
# MAME_ROMPATH), with the test MegaCart opened as the menu opens a .sgm
if wanted sgm-need; then
    if ! bios_extract "$out/coleco.rom" 2>/dev/null; then
        echo "sgm-need"; echo "  (skipped: no BIOS: set CV_BIOS, or MAME_ROMPATH to the folder with coleco.zip)"
    elif sgm_carts; then
        card "$sgm_fat32:need" "$out/coleco.rom=/MAME/bios/coleco.rom" "$out/mega128.rom=/SGM/MEGA128.SGM"
        PC_CARD=$out/card-need.cdr PC_NEED0=/MAME/bios/coleco.rom PC_OPEN=/SGM/MEGA128.SGM PC_END=9000 \
            run sgm-need "$kit/src" 'note "MEGA128 [0-9]+L' '!cvsd_need_bad' 'back to the menu'
        # another version of the BIOS (here coleco.rom with 16 bytes in its
        # middle changed: a console's own, or a misread copy): taken, as
        # it starts as every ColecoVision BIOS does
        python3 -I -c 'import sys; d = bytearray(open(sys.argv[1], "rb").read()); d[4096:4112] = bytes(16); open(sys.argv[2], "wb").write(d)' \
            "$out/coleco.rom" "$out/coleco-other.rom"
        card "$sgm_fat32:other" "$out/coleco-other.rom=/MAME/bios/other.rom" "$out/mega128.rom=/SGM/MEGA128.SGM"
        PC_CARD=$out/card-other.cdr PC_NEED0=/MAME/bios/other.rom PC_OPEN=/SGM/MEGA128.SGM PC_END=3000 \
            run sgm-need-other "$kit/src" '!cvsd_need_bad' "!that isn't the BIOS"
    fi
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && if [ $have_mame = 1 ]; then echo "all checks passed (pictures: $out/*/screen.png)"
else echo "all checks passed on the models, with no MAME step (above: why) (pictures: $out/*/screen.png)"; fi
exit $status
