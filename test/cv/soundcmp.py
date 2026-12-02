#!/usr/bin/env python3
"""soundcmp.py MAME.wav PLUGIN.wav -- the plugin's sound against MAME's, a
frame at a time.

MAME.wav is MAME's machine (compare.sh -wav's mame.wav), PLUGIN.wav the
plugin's lists played to the real kernel on MAME's console (plugin.wav).
The two start at different moments (the replay's kernel starts its lists
when it's ready), so this finds the plugin's lag from the two loudness
curves, a value each 1/60 s, within 3 seconds. Then, over the frames where
either has sound (above -60 dBFS), it prints how alike the curves are
(the correlation of their dB), the mean level difference, and the share
of frames within 3 dB. Tones are compared by their loudness only: the
console's chip and MAME's start their square waves at other moments, so
the waves themselves don't line up. Python's standard library only.
"""
import array
import math
import sys
import wave


def load(path):
    w = wave.open(path)
    if w.getsampwidth() != 2:
        sys.exit(f"soundcmp.py: {path} isn't 16-bit PCM")
    n, rate = w.getnchannels(), w.getframerate()
    a = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder == "big":
        a.byteswap()
    if n > 1:
        a = array.array("d", (sum(a[i:i + n]) / n for i in range(0, len(a), n)))
    return rate, a


def curve(rate, a):
    """dBFS of each 1/60 s, its own mean taken away"""
    step = rate / 60
    out = []
    k = 0
    while int((k + 1) * step) <= len(a):
        b = a[int(k * step):int((k + 1) * step)]
        m = sum(b) / len(b)
        p = sum((x - m) * (x - m) for x in b) / len(b)
        out.append(10 * math.log10(p / (32768.0 * 32768.0)) if p > 0 else -120.0)
        k += 1
    return out


def corr(x, y):
    n = len(x)
    if n < 2:
        return 0.0
    mx, my = sum(x) / n, sum(y) / n
    sxy = sum((a - mx) * (b - my) for a, b in zip(x, y))
    sxx = sum((a - mx) ** 2 for a in x)
    syy = sum((b - my) ** 2 for b in y)
    return sxy / math.sqrt(sxx * syy) if sxx > 0 and syy > 0 else 0.0


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    m = curve(*load(sys.argv[1]))
    p = curve(*load(sys.argv[2]))
    floor = -60.0

    def pairs(lag):
        return [(m[i], p[i + lag]) for i in range(len(m))
                if 0 <= i + lag < len(p) and (m[i] > floor or p[i + lag] > floor)]

    best = None
    for lag in range(-180, 181):
        pr = pairs(lag)
        if len(pr) < 60:
            continue
        c = corr([max(a, floor) for a, _ in pr], [max(b, floor) for _, b in pr])
        if best is None or c > best[0]:
            best = (c, lag)
    if best is None:
        print("soundcmp: both silent (no frame above -60 dBFS)")
        return
    c, lag = best
    pr = pairs(lag)
    d = [max(b, floor) - max(a, floor) for a, b in pr]
    near = sum(1 for x in d if abs(x) <= 3) / len(d)
    only_m = sum(1 for a, b in pr if a > floor + 20 and b <= floor)
    only_p = sum(1 for a, b in pr if b > floor + 20 and a <= floor)
    print(f"soundcmp: the plugin {lag} frames ({lag * 1000 / 60:.0f} ms) after MAME; over {len(pr)} frames with "
          f"sound: loudness curves alike {c:.3f}, plugin {sum(d) / len(d):+.1f} dB on average, "
          f"{near * 100:.0f}% of frames within 3 dB; {only_m} frames loud in MAME only, {only_p} in the plugin only")


main()
