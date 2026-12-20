#!/bin/sh
# test/bench.sh CART [armcount.py options] -- the cart's time for each list
# of a game: test/bench.c built for the M33 and counted by the kit's
# tools/armcount (its venv in ARM_PY, default ~/armcount-venv). The game
# runs with test/cv/start.txt's inputs (SCRIPT=FILE for others), from the
# PSRAM if it's a MegaCart.
# The BIOS: CV_BIOS, or coleco.zip in MAME_ROMPATH, found by its CRC
# (tools/mame/bios.sh's bios_extract). Options go to armcount.py, such as
# --lists 3600 --from 2 --profile.
#
#   MAME_ROMPATH=~/mame/roms test/bench.sh ~/games/game.rom --lists 3600 --from 2
#
# BENCH_HOST=1 builds it for this computer instead and runs it there (as
# fast as it goes: a check that it runs, not the cart's time), a MegaCart
# in the stand-in PSRAM (BENCH_PSRAM, the cart's file).
set -e
here=$(cd "$(dirname "$0")" && pwd)
kit=$(cd "$here/.." && pwd)
cart=${1:?usage: test/bench.sh CART [armcount.py options]}
shift
[ -f "$cart" ] || { echo "bench.sh: no $cart" >&2; exit 2; }
out=${TMPDIR:-/tmp}/sgm-bench
mkdir -p "$out"
# the BIOS, by its CRC (tools/mame/bios.sh)
. "$kit/tools/mame/bios.sh"
bios_extract "$out/bios.rom" || exit 1
# the bench's data: "SGMB", sizes, the BIOS, the cart (32K or less), the script
python3 -I - "$cart" "${SCRIPT:-$here/cv/start.txt}" "$out/data.bin" "$out/bios.rom" <<'PY' || exit 1
import struct, sys
cart, script, out, bios = sys.argv[1:5]
c = open(cart, "rb").read()
s = open(script, "rb").read()
inline = c if len(c) <= 0x8000 else b""
open(out, "wb").write(b"SGMB" + struct.pack("<II", len(c), len(s)) + open(bios, "rb").read() + inline + s)
PY
size=$(wc -c < "$cart" | tr -d ' ')
srcs="$kit/src/lists.c $kit/src/pcm.c $kit/lib/tms9918/tms.c $kit/lib/tms9918/mirror.c $kit/lib/ay2sn/ay2sn.c $kit/lib/arcade/arclist.c $kit/lib/arcade/arcdac.c"
if [ -n "${BENCH_HOST:-}" ]; then
    # shellcheck disable=SC2086
    "$kit/tools/armcount/host.sh" "$out/bench" "$here/bench.c" --hot "$kit/src/cv.c" $srcs -- -I"$kit/src" -DZ80_NO_TRACE
    BENCH_DATA=$out/data.bin BENCH_PSRAM=$cart "$out/bench"
    exit
fi
# shellcheck disable=SC2086
"$kit/tools/armcount/build.sh" "$out/bench.elf" "$here/bench.c" --hot "$kit/src/cv.c" $srcs -- -I"$kit/src" -DZ80_NO_TRACE
psram=
[ "$size" -gt 32768 ] && psram="--load 0x11000000=$cart"
# shellcheck disable=SC2086
"${ARM_PY:-$HOME/armcount-venv/bin/python3}" "$kit/tools/armcount/armcount.py" "$out/bench.elf" \
    --load bench_data="$out/data.bin" $psram "$@"
