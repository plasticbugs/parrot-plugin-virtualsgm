#!/bin/sh
# test/cv/compare.sh NAME CART [options] -- the plugin's machine (src/cv.c,
# built for the Mac as test/cv/model.c) against MAME's ColecoVision, frame by
# frame, with the kit's tools/mame-compare: the Z80's registers, all its
# memory, the video chip's RAM and registers, the sound chips' registers,
# and the pictures.
#
#   -sgm           MAME with the Super Game Module (coleco -exp sgm), and its
#                  AY in the compare. Without it, a console with no module,
#                  as a plain game expects (the plugin always has the module,
#                  which is off until a game turns it on)
#   -frames N      frames (default 1800, 30 seconds)
#   -script FILE   input events, "frame port hex" lines: the ports are
#                  :STD_JOY1 (1 up, 2 right, 4 down, 8 left, 40 fire) and
#                  :STD_KEYPAD1 (bit n the key n, 400 #, 800 *, 4000 the
#                  right fire), :STD_JOY2 and :STD_KEYPAD2; 1 is pressed
#   -pixevery N    every Nth frame's picture (default 30)
#   -trace F T     instruction traces of frames F+1 to T too, MAME's and the
#                  model's, and where they first differ
#   -wav           the sound: MAME's machine to mame.wav, and the plugin's
#                  lists (the model's, lists.bin) played to the SDK's real
#                  kernel on MAME's console to plugin.wav
#                  (tools/mame-replay.sh), then both measured and checked
#                  (tools/wavlevel.py --check --emulator: no louder than
#                  the game) and compared a frame at a time (soundcmp.py)
#   -turns         the mirror's sprite turns on, as the plugin has them, and
#                  the console's pictures in console.pix (the machine's
#                  aren't changed by them, so the compare is the same)
#
# The BIOS: CV_BIOS, or coleco.zip in MAME_ROMPATH, found by its CRC
# (tools/mame/bios.sh's bios_extract); MAME and the model both get that
# file. Never put the BIOS or a game in the repository. Output in
# $TMPDIR/sgm-compare/NAME. MAME runs headless, as the kit's tools run it,
# with the cartridge and the module as -media options.
set -e
here=$(cd "$(dirname "$0")" && pwd)
kit=$(cd "$here/../.." && pwd)
die() { echo "compare.sh: $*" >&2; exit 2; }
[ $# -ge 2 ] || die "usage: compare.sh NAME CART [-sgm] [-frames N] [-script FILE] [-pixevery N] [-trace F T] [-wav] [-turns]"
name=$1; cart=$2; shift 2
[ -f "$cart" ] || die "no cartridge $cart"
sgm=; frames=1800; script=; pixevery=30; tfrom=; tto=; wav=; turns=
while [ $# -gt 0 ]; do
    case $1 in
    -sgm) sgm=1; shift ;;
    -frames) frames=$2; shift 2 ;;
    -script) [ -f "$2" ] || die "no script $2"; script=$(cd "$(dirname "$2")" && pwd)/$(basename "$2"); shift 2 ;;
    -pixevery) pixevery=$2; shift 2 ;;
    -trace) tfrom=$2; tto=$3; shift 3 ;;
    -wav) wav=1; shift ;;
    -turns) turns=1; shift ;;
    *) die "what is $1?" ;;
    esac
done
command -v mame >/dev/null 2>&1 || die "mame isn't installed"

out=${TMPDIR:-/tmp}/sgm-compare/$name
rm -rf "$out"; mkdir -p "$out"
work=${TMPDIR:-/tmp}/sgm-compare/.work
mkdir -p "$work"

# the model, built when its sources are newer
model=$work/model
srcs="$kit/src/cv.c $kit/src/cv.h $kit/src/pcm.c $kit/lib/tms9918/tms.c $kit/lib/tms9918/mirror.c $kit/lib/ay2sn/ay2sn.c
      $kit/lib/z80/z80.c $kit/test/host/tms9918.c $here/model.c"
build=0
[ -x "$model" ] || build=1
for s in $srcs; do [ "$s" -nt "$model" ] && build=1; done
if [ $build = 1 ]; then
    # shellcheck disable=SC2086
    cc -std=c11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -DCV_TRACE \
        -I"$kit/src" -I"$kit/lib" -I"$kit/tools/mame-compare" -I"$kit/test/host" \
        "$kit/src/cv.c" "$kit/src/pcm.c" "$kit/lib/tms9918/tms.c" "$kit/lib/tms9918/mirror.c" "$kit/lib/ay2sn/ay2sn.c" \
        "$kit/test/host/tms9918.c" "$here/model.c" -o "$model"
fi

# the BIOS, by its CRC, for the model, and in a coleco.zip for MAME
. "$kit/tools/mame/bios.sh"
bios_extract "$out/bios.rom" || die "no BIOS: set CV_BIOS, or MAME_ROMPATH to the folder with coleco.zip"
zip=$out/coleco.zip
python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[2], "w").write(sys.argv[1], "coleco.rom")' "$out/bios.rom" "$zip"
cp "$cart" "$out/cart.rom"

desc=$here/coleco.desc
media=
[ -z "$sgm" ] || { desc=$here/coleco-sgm.desc; media="-media exp sgm"; }

# MAME's side
# shellcheck disable=SC2086
"$kit/tools/mame-compare/mame-dump.sh" "$desc" "$out" -roms "$zip" -media cart "$out/cart.rom" $media -frames "$frames" \
    -pixevery "$pixevery" ${script:+-script "$script"} ${wav:+-wav "$out/mame.wav"} >/dev/null
# the model's
"$model" "$out/bios.rom" "$out/cart.rom" -frames "$frames" -dump "$out/model.dump" -pix "$out/model.pix" \
    -pixevery "$pixevery" ${script:+-script "$script"} ${sgm:+-sgm} -lists "$out/lists.bin" \
    ${turns:+-turns -cpix "$out/console.pix"} > "$out/model.txt"
cat "$out/model.txt"
status=0
python3 -I "$kit/tools/mame-compare/compare.py" "$desc" "$out/mame.dump" "$out/model.dump" \
    "$out/mame.pix" "$out/model.pix" > "$out/compare.txt" 2>&1 || status=$?
cat "$out/compare.txt"
if [ $status != 0 ]; then
    python3 -I "$kit/tools/png256.py" diff "$out/mame.pix" "$out/model.pix" --out "$out/first.png" > "$out/pixdiff.txt" 2>&1 || true
    head -5 "$out/pixdiff.txt"
fi

# the sound
if [ -n "$wav" ]; then
    if MAME_WAV="$out/plugin.wav" "$kit/tools/mame-replay.sh" "$out/lists.bin" "$out/replay" $((frames / 60 + 20)) \
        > "$out/replay.log" 2>&1; then
        python3 -I "$kit/tools/wavlevel.py" "$out/mame.wav" "$out/plugin.wav" | tee "$out/wavlevel.txt"
        python3 -I "$kit/tools/wavlevel.py" --check --emulator --span "$out/mame.wav" "$out/plugin.wav" \
            > "$out/wavcheck.txt" 2>&1 || status=1
        grep -E ': (OK|FAIL)' "$out/wavcheck.txt" || cat "$out/wavcheck.txt"
        python3 -I "$here/soundcmp.py" "$out/mame.wav" "$out/plugin.wav" | tee "$out/soundcmp.txt"
    else
        echo "sound: the replay failed ($out/replay.log)"; status=1
    fi
fi

# the traces
if [ -n "$tfrom" ]; then
    # shellcheck disable=SC2086
    "$kit/tools/mame-compare/mame-trace.sh" "$desc" "$out/trace" -roms "$zip" -media cart "$out/cart.rom" $media \
        -from "$tfrom" -frames "$tto" ${script:+-script "$script"} >/dev/null
    "$model" "$out/bios.rom" "$out/cart.rom" -frames "$tto" ${script:+-script "$script"} -trace "$out/trace/model.txt" \
        -tfrom $((tfrom + 1)) -tto $((tto + 1)) -quiet
    # the registers and the PC, without MAME's interrupt lines and the frame marks
    grep -v '^--' "$out/trace/trace-maincpu.txt" | grep ':' | grep -v '^(' | cut -d: -f1 | sed 's/ *$//' > "$out/trace/mame.cut"
    grep -v '^--' "$out/trace/model.txt" | cut -d: -f1 > "$out/trace/model.cut"
    m=$(wc -l < "$out/trace/mame.cut" | tr -d ' ')
    d=$(cmp "$out/trace/mame.cut" "$out/trace/model.cut" 2>/dev/null | sed -n 's/.* line \([0-9]*\).*/\1/p')
    if [ -z "$d" ] && cmp -s "$out/trace/mame.cut" "$out/trace/model.cut"; then
        echo "trace: frames $((tfrom + 1))-$tto, $m instructions, the same"
    else
        echo "trace: frames $((tfrom + 1))-$tto, $m instructions in MAME's; first difference at instruction ${d:-(the end)}:"
        n=${d:-$m}
        a=$((n > 3 ? n - 3 : 1))
        sed -n "$a,$((n + 2))p" "$out/trace/mame.cut" > "$out/trace/mame.near"
        sed -n "$a,$((n + 2))p" "$out/trace/model.cut" > "$out/trace/model.near"
        diff "$out/trace/mame.near" "$out/trace/model.near" | sed 's/^/  /' || true
        status=1
    fi
fi
exit $status
