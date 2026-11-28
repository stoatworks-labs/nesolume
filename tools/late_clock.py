#!/usr/bin/env python3
"""The glitches and the wave still work when the host's clock is big.

Resolume's clock is not small. Arena 7.29 on macOS sent 88,113 s a minute after
it launched, and every glitch is chosen by a sin() hash of the glitch key, which
counts ticks of that clock. Handed the raw key, Apple's GPU gave up: any Garbage
at all made every cell garbage and then palette entry 0, a black frame, and
Shake, Block, Line and Wave did nothing. The harness starts its clock at zero,
so nothing offline saw it until this.

So: the NES, each glitch control and the wave on its own, at 1 s, at Arena's
measured clock and at ten days. At each late time every frame must have a
picture in it, and every control must still move the picture by at least a
fifth of what it moves it by at 1 s. The glitch content is random, so each is
measured at three moments a fraction of a second apart and the largest change
counts.

    python3 tools/late_clock.py              must pass
    python3 tools/late_clock.py --negative   the shaders get the raw clock, as
                                             1.1.1 did: must FAIL (exit 0 if it
                                             does, 1 if it passes)
"""
import os
import struct
import subprocess
import sys
import tempfile
import zlib

NETEST = os.environ.get("NETEST", "./build/netest")
W, H = "480", "270"
BASE = {"Console": 2}  # the NES, at its defaults: Glitch Rate 0.3
CONTROLS = [("Garbage", 0.3), ("Block Glitch", 0.7), ("Line Glitch", 0.8),
            ("Palette Glitch", 0.6), ("Shake", 0.5), ("Wave", 0.5)]
TIMES = [("1 s", 1.0), ("Arena 7.29's clock", 88113.55), ("ten days", 864000.0)]
MOMENTS = [0.0, 0.37, 0.74]
SC = tempfile.mkdtemp(prefix="nelate")


def render(sets, at, negative):
    path = os.path.join(SC, "frame.png")
    args = [NETEST, "--out", path, "--width", W, "--height", H, "--frames", "5", "--time", str(at)]
    if negative:
        args.append("--unwrapped-clock")
    for k, v in {**BASE, **sets}.items():
        args += ["--set", f"{k}={v}"]
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode != 0:
        print("render failed:", r.stdout, r.stderr)
        sys.exit(2)
    return pixels(open(path, "rb").read())


def pixels(png):
    i = 8; idat = b""; w = h = 0
    while i < len(png):
        ln = struct.unpack(">I", png[i:i + 4])[0]; t = png[i + 4:i + 8]; d = png[i + 8:i + 8 + ln]
        if t == b"IHDR":
            w, h = struct.unpack(">II", d[:8])
        if t == b"IDAT":
            idat += d
        i += 12 + ln
    raw = zlib.decompress(idat); stride = w * 4
    return b"".join(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)] for y in range(h))


def spread(p):
    """Standard deviation of the green channel: 0 for a flat frame."""
    g = p[1::4]; n = len(g); m = sum(g) / n
    return (sum((x - m) ** 2 for x in g) / n) ** 0.5


def change(a, b):
    """Mean of the largest channel difference per pixel, in levels."""
    total = 0
    for i in range(0, len(a), 4):
        total += max(abs(a[i] - b[i]), abs(a[i + 1] - b[i + 1]), abs(a[i + 2] - b[i + 2]))
    return total / (len(a) / 4)


def measure(at, negative):
    moved = {name: 0.0 for name, _ in CONTROLS}
    flattest = 1e9
    for m in MOMENTS:
        plain = render({}, at + m, negative)
        flattest = min(flattest, spread(plain))
        for name, value in CONTROLS:
            frame = render({name: value}, at + m, negative)
            flattest = min(flattest, spread(frame))
            moved[name] = max(moved[name], change(plain, frame))
    return moved, flattest


def main():
    negative = "--negative" in sys.argv[1:]
    failures = 0
    reference = None
    for label, at in TIMES:
        moved, flattest = measure(at, negative)
        if reference is None:
            reference = moved
        line = ", ".join(f"{n} {moved[n]:.2f}" for n, _ in CONTROLS)
        print(f"late  {label:20s} flattest frame std {flattest:5.1f}; levels moved: {line}")
        if flattest < 8.0:
            print(f"late    FAIL a frame at {label} is flat (std {flattest:.1f}): no picture in it")
            failures += 1
        for name, _ in CONTROLS:
            want = max(0.25, 0.2 * reference[name])
            if moved[name] < want:
                print(f"late    FAIL {name} at {label} moves the picture {moved[name]:.2f} levels, "
                      f"wants {want:.2f} (it moves it {reference[name]:.2f} at 1 s)")
                failures += 1
    if negative:
        if failures:
            print(f"late: the raw clock fails, as it must ({failures} failure(s))")
            return 0
        print("late: FAILED -- the raw clock passed, so this check cannot see the bug")
        return 1
    print("late: all ok" if failures == 0 else f"late: {failures} FAILURE(S)")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
