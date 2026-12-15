#!/usr/bin/env python3
# test/carts/mkmega.py OUT [--banks N] [--bios FILE] -- a test MegaCart of N
# banks of 16K (default 8, 128K; at most 256, 4 MB, which picks its banks
# at FF00-FFFF: see megacart.asm). Banks 0 to N-2 are made here: at
# C100 "ld a,N; ret", and bytes from a fixed seed. Bank N-1, the one a
# MegaCart keeps at 8000-BFFF, is test/carts/megacart.asm, assembled with
# sjasmplus. The file is the banks in order, so the last 16K is bank N-1.
# Nothing here comes from a game: the cart can go anywhere.
#
# --bios FILE also writes an 8K stand-in for the ColecoVision BIOS, so the
# test cart runs where the real BIOS isn't (CI): it jumps to the cart's
# start (800A), and its RST and NMI vectors go to the cart's (800C-8021),
# as the BIOS's do. It has none of the BIOS's routines, its font or its
# title screen, and only this cart runs on it.
STAND_IN = {
    0x0000: [0xF3, 0x31, 0x00, 0x74, 0x2A, 0x0A, 0x80, 0xE9],    # di; ld sp,7400h; ld hl,(800Ah); jp (hl)
    0x0008: [0xC3, 0x0C, 0x80], 0x0010: [0xC3, 0x0F, 0x80], 0x0018: [0xC3, 0x12, 0x80],
    0x0020: [0xC3, 0x15, 0x80], 0x0028: [0xC3, 0x18, 0x80], 0x0030: [0xC3, 0x1B, 0x80],
    0x0038: [0xC3, 0x1E, 0x80], 0x0066: [0xC3, 0x21, 0x80],
}
import argparse, os, re, shutil, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(os.path.dirname(here))
FONT = os.path.join(root, "sdk", "firmware", "revc", "midihello", "font8.h")

def bank_sum(b, banks):             # megacart.asm's sum: C000 to SUM_END, every SUM_STEP'th byte, 16 bits
    end, step = (0x3E00, 16) if banks > 32 else (0x3FC0, 4)
    return sum(b[i] for i in range(0, end, step)) & 0xFFFF

def made_bank(n):
    b = bytearray(0x4000)
    x = 0x2545F491 ^ (n * 0x9E3779B9 & 0xFFFFFFFF)
    for i in range(len(b)):
        x ^= x << 13 & 0xFFFFFFFF
        x ^= x >> 17
        x ^= x << 5 & 0xFFFFFFFF
        b[i] = x & 0xFF
    b[0x100:0x103] = bytes([0x3E, n, 0xC9])
    return bytes(b)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--banks", type=int, default=8)
    ap.add_argument("--sjasmplus", default=shutil.which("sjasmplus"))
    ap.add_argument("--bios")
    a = ap.parse_args()
    if a.banks < 4 or a.banks > 256 or a.banks & (a.banks - 1):
        sys.exit("mkmega.py: --banks is a power of 2 from 4 to 256")
    if not a.sjasmplus:
        sys.exit("mkmega.py: needs sjasmplus")
    rows = re.findall(r"\{(0x[^{}]*)\}", open(FONT).read())
    font = [[int(v, 16) for v in r.split(",")] for r in rows]
    if len(font) != 64 or any(len(r) != 8 for r in font):
        sys.exit("mkmega.py: font8.h isn't 64 characters of 8 bytes")
    banks = [made_bank(n) for n in range(a.banks - 1)]
    with tempfile.TemporaryDirectory() as tmp:
        for f in ("megacart.asm",):
            shutil.copy(os.path.join(here, f), tmp)
        with open(os.path.join(tmp, "font.inc"), "w") as f:
            for r in font:
                f.write("    db " + ", ".join("%03Xh" % v for v in r) + "\n")
        def assemble(sums):
            with open(os.path.join(tmp, "sums.inc"), "w") as f:
                for i in range(0, len(sums), 16):
                    f.write("    dw " + ", ".join("%05Xh" % v for v in sums[i:i + 16]) + "\n")
            r = subprocess.run([a.sjasmplus, "--nologo", "--msg=war", "-DNBANKS=%d" % a.banks,
                                "--raw=fixed.bin", "megacart.asm"], cwd=tmp, capture_output=True, text=True)
            if r.returncode:
                sys.exit("mkmega.py: sjasmplus:\n" + r.stdout + r.stderr)
            b = open(os.path.join(tmp, "fixed.bin"), "rb").read()
            if len(b) != 0x4000:
                sys.exit("mkmega.py: the fixed bank is %d bytes" % len(b))
            return b
        fixed = assemble([0] * a.banks)
        sums = [bank_sum(b, a.banks) for b in banks] + [bank_sum(fixed, a.banks)]
        fixed = assemble(sums)
        if bank_sum(fixed, a.banks) != sums[-1]:
            sys.exit("mkmega.py: the fixed bank's sum moved")
    with open(a.out, "wb") as f:
        for b in banks + [fixed]:
            f.write(b)
    print("%s: %d banks, %dK" % (a.out, a.banks, a.banks * 16))
    if a.bios:
        b = bytearray([0xFF] * 0x2000)
        for at, code in STAND_IN.items():
            b[at:at + len(code)] = bytes(code)
        open(a.bios, "wb").write(b)
        print("%s: a stand-in BIOS for the test cart" % a.bios)

main()
