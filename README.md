# NESolume

> **AI-assisted project.** This codebase was created with [Claude](https://claude.com/claude-code)
> (Anthropic), directed and reviewed by a human author. I've checked the chain
> numerically with an offline harness that drives the real plugin class without a host:
> every pixel lands in its console's palette even with corruption at full, every control
> changes the picture, and presets match their hand-set values byte for byte. The Amiga, new
> in v1.1.0, gets the same treatment, and every existing console still renders byte for byte
> as it did in v1.0.7 (see [Status](#status)). v1.1.2 is the first to have been loaded into
> Resolume on macOS: Arena 7.29, driven by its REST API, where it turned up a bug the harness
> couldn't see, because Resolume's clock is far bigger than the harness's. On Windows it
> has been run in Arena 7.27.1 on a VM with software rendering: every control moved the picture
> and the twelve presets recall exactly. Check it in your own rig before trusting it in a show.

Retro console video hardware for [Resolume](https://resolume.com) Arena and
Avenue, as an FFGL effect: the raster, the palette, the attribute cells, and
all the ways they went wrong.

**Video:** [The Amiga, in 57 seconds](https://www.youtube.com/watch?v=Y0gmZVjUg8A)
 · [the nine consoles, from v1.0](https://www.youtube.com/watch?v=a3zUwJ6kPfM)

The [project page](https://stoatworks-labs.com/software/nesolume/) has the downloads, the [user guide](https://stoatworks-labs.com/software/nesolume/guide/) and the video.

![NES: the 2C02 palette with dither and attribute clash](docs/nes.png)

<sub>The harness test card through the NES: posterised into the 2C02 palette,
Bayer dither working the gradients, and the 16×16 attribute areas bleeding
hue just the way the hardware forced them to. All rendered by `netest`, the
repo's offline harness.</sub>

| | |
| --- | --- |
| ![Game Boy with the LCD grid](docs/gameboy.png) | ![ZX Spectrum at full attribute clash](docs/clash.png) |
| Game Boy: four greens and the LCD cell grid | ZX Spectrum, Attribute Clash at full: one cell, one hue |

![Mega Drive with corrupted VRAM](docs/corrupted.png)

<sub>The same card through a Mega Drive whose VRAM has stopped being told the
truth: torn lines, displaced tiles, rotated palettes and garbage tiles, with
every pixel still a colour the machine could produce.</sub>

NESolume averages the picture down onto a real machine's raster, forces it
through that machine's colour system with the attribute cells enforced, and
scales it back up as fat pixels, which is a fair bit more than a pixelate
filter with a tint on it. The artefacts you'd recognise fall out of the
constraints rather than being drawn on:

| What you see | Why it happens |
| --- | --- |
| **Chunky dithered gradients** | The palette has a handful of levels, so an ordered dither trades resolution for colour — the same trade every 16-bit artist made by hand. |
| **Attribute clash** | An attribute cell could use one sub-palette, usually a ramp of one hue. Within a cell you keep your own brightness but not your own colour, so two objects crossing a cell bleed into each other. |
| **Glitches that stay in palette** | Corruption happens to the *indices*, before colour choice — a real glitch scrambled CRAM and tile pointers, not the DAC. Nothing a broken cartridge showed was ever outside the palette, and nothing here is either. |
| **Blocks and torn lines that land cleanly** | Displacement is scroll-register damage: whole raster pixels, whole tiles, wrapping around the edge the way a scroll register wraps. |

Two things follow from modelling it this way. The controls interact the way
the hardware did: palette corruption on a Game Boy can only choose among four
greens, and attribute clash on a machine with a generous palette is mild,
because the palette is generous. And everything is resolution-independent.
The expensive work runs at the console raster, so 4K costs barely more than
1080p.

## The consoles

| Console | Raster | Colour system | Attribute cell |
| --- | --- | --- | --- |
| **Custom** | 240 lines | 1–8 bits per channel, from the Colour Depth slider | 8×8 |
| **Game Boy** | 144 | the four DMG greens | 8×8 |
| **NES** | 240 | the 2C02's 64-entry master palette | 16×16 — the real attribute-area size, and why NES clash is so chunky |
| **ZX Spectrum** | 192 | 15 colours (8 basic, 7 bright) | 8×8 — the machine that made clash famous |
| **Commodore 64** | 200 | Pepto's 16 VIC-II colours | 8×8 |
| **Master System** | 192 | 2 bits per channel (64 colours) | 8×8 |
| **Mega Drive** | 224 | 3 bits per channel (512) | 8×8 |
| **SNES** | 224 | 5 bits per channel (32,768) | 8×8 |
| **PlayStation** | 240 | 5 bits per channel | 8×8 |
| **Amiga** (v1.1.0) | 320 or 640 wide × 256 or 200 lines, doubled laced | 12-bit colour registers, chosen for the picture: 32, Extra Half-Brite's 64, or HAM6 | none — every pixel indexes the registers on its own |

The raster is the console's line count, and the width follows your
composition's aspect so pixels stay square on screen. Pixel Size scales the whole raster
from quarter-size pixels to four-times chunky, with native at the centre. The
Amiga is the exception, below.

## The Amiga

Added in v1.1.0, at the end of the Console list so every saved composition
keeps its machine. The Amiga's display modes are just the kind of constraint
this plugin models, and one of them is famous:

| Mode | The constraint | What you see |
| --- | --- | --- |
| **OCS 32 Colours** | Five bitplanes index 32 colour registers. | A picture posterised into 32 colours chosen for it. |
| **Extra Half-Brite** | A sixth bitplane shows register *n* with every gun shifted right one bit. | 64 colours: 32 chosen, and their exact dark twins. |
| **HAM6** | Hold-and-modify: each pixel is one of 16 registers, **or the previous pixel with one gun changed**. | Colour smears rightwards off every hard edge. A change of all three guns takes at least three pixels to arrive; the encoder often spreads it wider, through midpoints, because that costs less error. That smear is the HAM fringe. |

Every colour is a **12-bit** register value (four bits a gun, 4,096 colours),
so a gradient bands in sixteen steps whatever the mode. The registers are
chosen per picture (k-means in 12-bit space, each frame starting from the
last so a moving picture's palette moves rather than jumps), or fixed.

The raster is the Amiga's own: **320 pixels by 256 lines** on a PAL low-res
screen, 200 on NTSC, 640 in high res, stretched to the composition the way a
monitor set to fill would, rather than square, because a HAM line being 320
pixels long *is* the constraint. High res fetches four bitplanes at most, so
it's 16 colours in every mode: the chipset couldn't do EHB or HAM there, and
neither does this.

**Interlace** doubles the lines and shows them as two fields, one of alternate
lines at a time, 50 or 60 fields a second from real elapsed time. A detail one
line high is in one field and not the next, so it flickers at 25 or 30 Hz and
horizontal edges twitter. That's the laced Workbench everyone remembers,
usually along with the headache. **Flicker Fixer** is the cure the period
sold: both fields woven into one steady frame.

HAM isn't a per-pixel choice, so it can't run in a shader. The line is encoded
exactly, on the CPU: a Viterbi over the previous pixel's colour whose state is
three 16×16 tables rather than 4,096 colours. On an M4 Max it costs about 4 ms
a frame for PAL low res (6 laced) on the CPU with eight threads. That's
measured by `netest --ham-cost` at 1080p on a heavily loaded M4 Max (load
average 21): the encoder alone is 2.3 ms on eight threads and 17 ms on one for
320×256, and choosing the registers plus the two read-backs is about 1 ms. The
other Amiga modes cost about 1 ms on the CPU. Most of the chain is still on the
GPU and still runs at the Amiga raster.

## Controls

Grouped in the inspector as **Picture**, **Distortion**, **Glitch**,
**Output**, **Preset** and, last, **Amiga**.

### Picture

| Control | What it is |
| --- | --- |
| **Console** | The machine. Sets the raster, the colour system and the attribute cell size. |
| **Pixel Size** | Raster scale. 0.5 is the console's native raster; up is chunkier. |
| **Colour Depth** | The Custom console's DAC, 1–8 bits per channel. The real consoles ignore it — their depth is in the table. |
| **Dither** | Ordered 4×4 Bayer, scaled to the quantisation step. |
| **Attribute Clash** | How strictly a cell shares its colours. 0 is per-pixel freedom; 1 is one hue per cell, Spectrum-style. |
| **Pixel Grid** | The dark boundary between fat pixels — an LCD's cell gaps. Fades itself out when pixels get too small on screen to have one. |

### Distortion

| Control | What it is |
| --- | --- |
| **Wave** | A sine on the horizontal scroll, per line, snapped to whole pixels — fine scroll had no fractional bits. |
| **Shake** | The whole frame knocked off its sync, re-rolled on the glitch clock. |

### Glitch

| Control | What it is |
| --- | --- |
| **Block Glitch** | Tile pointers reading the wrong address: whole attribute cells displaced by whole cells. |
| **Line Glitch** | Bands whose scroll register read back garbage: horizontal tears. |
| **Palette Glitch** | CRAM corruption: cells with their channels rotated or inverted *before* quantisation, so the result is wrong but legal. |
| **Garbage** | Tile pointers into memory that never held graphics: noise tiles, quantised like everything else. |
| **Glitch Rate** | How often the machine's luck changes. At 0 the corruption is a still — a crashed machine, not a screensaver. |

### Output

| Control | What it is |
| --- | --- |
| **Mix** | Wet/dry against the untouched input. |

**Preset** holds eight factory looks, from *Handheld* to *Kill Screen*.
Picking one copies its values into the sliders, and touching a covered slider
hands control back to Custom.

### Amiga

These only act when Console is **Amiga**. They sit after the About block
because adding them at the end is the only change that doesn't move an
existing parameter.

| Control | What it is |
| --- | --- |
| **Amiga Mode** | OCS 32 Colours, Extra Half-Brite or HAM6. Low res only; high res is 16 colours whichever you pick. |
| **Screen Mode** | PAL Low Res (320×256, 50 Hz), NTSC Low Res (320×200, 60 Hz), PAL High Res (640×256), NTSC High Res (640×200). |
| **Interlace** | Twice the lines, shown a field at a time. |
| **Flicker Fixer** | Weave both fields into one steady frame. Only does anything with Interlace on. |
| **Amiga Palette** | Per Frame: the registers chosen for the picture. Fixed: one content-independent set per mode (sixteen greys for HAM6, where every colour has to be built by modification and the fringes show most). |

Dither applies (at one 12-bit step for HAM6), and every glitch still happens
before colour choice, so a corrupted Amiga shows wrong registers, never an
illegal colour. Attribute Clash does nothing, because the Amiga didn't have
attribute cells.

## Presets in Resolume's own menu

Resolume's preset menu for the effect (the dropdown at the top of its panel)
carries the same eight looks and four more on the Amiga, which the plugin's
Preset control doesn't reach: **Amiga Workbench** (PAL low res, 32 registers
chosen for the picture), **HAM6 Fringes** (HAM6 on the fixed greys),
**Interlace Flicker** (PAL high res, laced: it flickers at 25 Hz on purpose)
and **Guru Meditation** (a crashed Amiga, frozen). The eight set the Preset
control to match, so the two dropdowns agree. None of them store Mix.

There is nothing to install. The first time Arena or Avenue loads the plugin
it writes them into `Documents/Resolume Arena/Presets/Video Effects/SW NESolume/`,
before Resolume reads that folder, so they're there on the first launch.
They're ordinary Resolume presets: the plugin only ever replaces one it wrote
and you haven't changed, so an edited preset keeps your edit and a deleted one
stays deleted. Delete the whole folder to get them all back, or set
`STOATWORKS_ARENA_PRESETS=off` to stop the plugin writing anything.

The preset XML is committed under `presets/arena/` and compiled into the
plugin. Its source is `presets/arena.json` (the eight, generated from
`source/Presets.h` by `tools/arena_presets_table.py`) and
`presets/arena-extra.json` (the Amiga four), built by
`stoatworks-backend/resolume-presets`.

## Try it in your browser

**<https://nesolume-demo.stoatworks-labs.com>**

This is the GLSL from `source/shaders/`, copied across unedited and run in
WebGL2 over clips generated in the page, with the parameters this plugin's
constructor declares, rather than the plugin itself. There's nothing to
install, and nothing you load leaves your machine.

All four stages run, at the console raster. Pick the ZX Spectrum, turn
Attribute Clash to full and drag your own image in to watch the cells argue
about it. Or check the plugin's claim for yourself: every glitch control at
full on a fixed-palette console still never produces a colour the machine
couldn't.

The Amiga is there too. Its CPU half (choosing the registers, and the exact
HAM6 encoder) is a JavaScript port of `source/Amiga.cpp`, checked against the
C++ line for line by `demo/tools/check_port.sh`, and it runs in Web Workers
because it's about ten times slower than the plugin. While it's playing, the
page shows the last finished encode, a few frames behind the clip, and says so.

It's a port, so it isn't evidence about the plugin: a browser isn't Resolume,
and its console table is a second copy of `source/Consoles.cpp` that's
maintained separately. The numbers worth trusting are in [Status](#status),
and they come from the offline harness in this repo.

<!-- downloads:start -->

## Download

**[v1.1.2](https://github.com/stoatworks-labs/nesolume/releases/tag/v1.1.2)** — prebuilt for macOS, Windows and Linux. Pick your platform:

<details>
<summary><b>macOS</b> — Universal (Apple Silicon + Intel)</summary>

| Build | Download | Size |
| --- | --- | --- |
| Universal (Apple Silicon + Intel) · .dmg disk image | [`nesolume-1.1.2-macos-universal.dmg`](https://github.com/stoatworks-labs/nesolume/releases/download/v1.1.2/nesolume-1.1.2-macos-universal.dmg) | 306 KB |
| Universal (Apple Silicon + Intel) · .zip archive | [`nesolume-macos-universal.zip`](https://github.com/stoatworks-labs/nesolume/releases/latest/download/nesolume-macos-universal.zip) | 256 KB |
| Universal (Apple Silicon + Intel) · .zip archive (OpenFX — Resolve, Vegas, Nuke) | [`nesolume-ofx-macos-universal.zip`](https://github.com/stoatworks-labs/nesolume/releases/latest/download/nesolume-ofx-macos-universal.zip) | 236 KB |

</details>

<details>
<summary><b>Windows</b> — x64</summary>

| Build | Download | Size |
| --- | --- | --- |
| x64 · .exe installer | [`nesolume-1.1.2-windows-x86_64-setup.exe`](https://github.com/stoatworks-labs/nesolume/releases/download/v1.1.2/nesolume-1.1.2-windows-x86_64-setup.exe) | 283 KB |
| x64 · .zip archive | [`nesolume-windows-x86_64.zip`](https://github.com/stoatworks-labs/nesolume/releases/latest/download/nesolume-windows-x86_64.zip) | 157 KB |
| x64 · .zip archive (OpenFX — Resolve, Vegas, Nuke) | [`nesolume-ofx-windows-x86_64.zip`](https://github.com/stoatworks-labs/nesolume/releases/latest/download/nesolume-ofx-windows-x86_64.zip) | 70 KB |

</details>

<details>
<summary><b>Linux</b> — x64</summary>

| Build | Download | Size |
| --- | --- | --- |
| x64 · .zip archive (OpenFX — Resolve, Vegas, Nuke) | [`nesolume-ofx-linux-x86_64.zip`](https://github.com/stoatworks-labs/nesolume/releases/latest/download/nesolume-ofx-linux-x86_64.zip) | 721 KB |

</details>

All builds, checksums and release notes: [github.com/stoatworks-labs/nesolume/releases](https://github.com/stoatworks-labs/nesolume/releases).

macOS builds are signed and notarised and open normally. The Windows builds are unsigned, so SmartScreen warns once.

<!-- downloads:end -->

## OpenFX — Resolve, Vegas, Nuke, Natron

The same machine model also builds as an OpenFX plugin, so it runs in DaVinci
Resolve (Edit and Color pages, and Fusion), Vegas Pro, Nuke and Natron. The
console table is the same code, the four GPU stages are mirrored on the CPU
constant for constant, and the glitch clock runs off the timeline frame, so
any frame renders identically however the host gets to it.

**Resolve's Fusion page reports the frame rate on the effect but not on its clips.**
The first OpenFX builds read a clip's rate, which Fusion leaves out, and failed
every render there. Now NESolume asks the output clip, the source clip and then the
effect, so in Fusion the glitch clock runs at the timeline's own rate (checked at 24
and 25 fps). It assumes 24 fps, Resolve's default timeline rate, only where a host
reports no rate at all.

Grab the `nesolume-ofx-*` zip for your platform from the release and copy
`NESolume.ofx.bundle` into the standard OpenFX folder, then restart the host:

```
macOS    /Library/OFX/Plugins/
Windows  C:\Program Files\Common Files\OFX\Plugins\
```

## Install

Drop the plugin into Resolume's plugin folder and restart it:

- **macOS** — `~/Documents/Resolume Arena/Extra Effects/` (or `Resolume Avenue`)
- **Windows** — `%USERPROFILE%\Documents\Resolume Arena\Extra Effects\`

It appears in the effects list as **SW NESolume**.

## Build

```bash
git clone --recurse-submodules https://github.com/stoatworks-labs/nesolume.git
```

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
```

macOS produces a universal (arm64 + x86_64) `NESolume.bundle`; Windows a
`.dll`. `cmake --install build` drops the bundle straight into the Resolume
folder above.

## Looking at it without Resolume

`netest` renders the real chain to a PNG through a headless GL context. It
drives the actual plugin class through the actual FFGL entry sequence, so it's
testing the shipped code rather than a copy of it.

```bash
./build/netest --out /tmp/frame.png --width 1920 --height 1080
```

```bash
./build/netest --list
```

```bash
./build/netest --out /tmp/crash.png --set "Console=6" --set "Block Glitch=0.7" --set "Palette Glitch=0.6"
```

Its default test card is built to make wrong answers visible rather than to
look nice: a hue-by-brightness field for the palette, overlapping discs
crossing attribute cells for the clash, a grey ramp for the levels, a
single-pixel checkerboard for the downsample.

`--pipe` puts real footage through the chain instead, reading raw RGBA frames
from stdin and writing them to stdout:

```bash
ffmpeg -i in.mov -f rawvideo -pix_fmt rgba - | ./build/netest --pipe --width 1920 --height 1080 --script params.txt | ffmpeg -f rawvideo -pix_fmt rgba -s 1920x1080 -r 30 -i - out.mp4
```

`--script` is parameter automation: a text file of `frame  Parameter Name
value` lines, linearly interpolated between keys.

## Status

Verified in Resolume Arena 7.29 on macOS (an M4 Max), by its REST API:

- **It loads, and all twelve presets are listed in Resolume's own menu and
  recall exactly**: every value the preset stores reads back from the
  effect as stored (`arena_presets.py check`).
- **The glitches work on Resolume's clock.** Arena sent the plugin 88,113 s
  a minute after a fresh launch: its clock doesn't count from launch. v1.1.1
  handed the glitch key and the wave's time to the GPU as they were, and at
  that size the shaders' sin() hash fell apart: any Garbage at all turned
  the frame into palette entry 0, black, and Shake, Block, Line and Wave did
  nothing. Dirty Cartridge, Corrupted VRAM and Kill Screen were black
  frames. Both are now wrapped on the CPU, in double precision, before they
  reach a shader, and those presets glitch in Arena as they do offline.
  `tools/late_clock.py` renders each glitch control and the wave at 1 s, at
  88,113.55 s and at ten days, and fails if any frame is flat or any control
  moves the picture less than a fifth as much as it does at 1 s; given the
  raw clock, as v1.1.1 had it, it fails. At t = 0 the fix renders byte for
  byte as before.

Verified through the offline harness on an M4 Max:

- **Adding the Amiga changed nothing else.** `tools/compat.py` renders 71
  configurations (every console, the faults, both ends of every old control,
  every preset, a 40-frame glitch run, the pipe mode with a cue sheet)
  through v1.0.7's own harness, built from its tag, and through this one, at
  1280×720 and 320×180: every byte identical, on the GPU and on Apple's
  software renderer. The 20 parameters v1.0.7 declared keep their index,
  name, type, default, group and option values, read against `oxbow probe`
  of the released v1.0.7 bundle. With the Amiga inserted mid-list instead of
  appended, the same check fails (41 differences).
- **HAM6 is optimal.** The per-line encoder's error equals an exhaustive
  search over every one of the 64 six-bit codes per pixel on 242 random lines
  of 1 to 6 pixels, its output is always displayable HAM6, and a greedy
  encoder loses to it on 50 of them.
- **A HAM edge arrives as the hardware allows.** Through the plugin, on
  PAL low res over the grey registers: an edge of one level in all three guns
  takes exactly 3 pixels (and a search of the codes says 3 is the fewest);
  a big edge, (2,9,5) to (15,3,11), takes 5, and never fewer than 3; an edge
  onto a register takes 1, at the edge. Letting HAM change two guns at once
  makes the check fail.
- **Every Amiga pixel is 12-bit and legal**, in all six mode and screen
  combinations with every fault on: OCS and high res stay on their registers,
  EHB on its 32 or their exact half-brite twins (and it really uses both),
  every HAM line sampled is displayable HAM6. Rounding the twins instead of
  shifting them, or nudging the registers off the 12-bit grid, fails it.
- **Interlace behaves.** In laced mode a changed odd line moves nothing in an
  even field and does move the odd one, and the other way round; a one-line
  detail is on, off, on at 50 fields/s and on, on, off, off sampled at 100 Hz;
  a uniform area doesn't move at all; the flicker fixer holds the detail
  steady; NTSC alternates at 60. A field clock that never advances fails it.
  On nine of Resolume's demo clips held still, laced mode changes at most
  1.2% of white field to field over the whole frame, 3.8% in the worst 40-px
  block.
- Every check holds at 1280×1024 and 320×180, on the GPU and on the software
  renderer, and one changed character in the interlace GLSL fails seven of
  them.
- **Every pixel is a legal colour of its console**, checked pixel-by-pixel
  against the master palettes with dither, clash and every corruption control
  switched on (`tools/verify.py`): all 4 Game Boy greens, 54 distinct NES
  colours out of the 2C02's 64 entries, all 15 Spectrum colours, all 16 C64
  colours, and the Custom console at 1 bit landing on exactly the 8 corners
  of the RGB cube.
- **All 20 controls demonstrably do something.** `tools/sweep.py` renders
  every parameter at both ends of its range and fails if any made no
  difference. It's the only way to catch a uniform name that doesn't match
  between the C++ and the GLSL, since that fails silently.
- **Presets are honest.** A preset renders byte-identically to setting its
  values by hand.
- **The chain is deterministic.** Two runs of the harness produce
  byte-identical frames; time comes from the host clock, so a re-render
  reproduces its glitches.
- **The Amiga costs more, on the CPU**: HAM6 about 4 ms a frame at PAL low
  res, 6 ms laced, the other modes about 1 ms (`netest --ham-cost`, a loaded
  M4 Max; see [The Amiga](#the-amiga)).
- **Cost is 0.17 ms/frame at 1080p and 0.56 ms at 4K.** The quantising runs
  at the console raster, so it barely scales with composition size. Both
  figures are from one machine, not from CI.

Not verified:

- **In Resolume, only what's above has been run**: no show, no real
  footage, no speed measured in the host. On Windows, Arena 7.27.1 on a VM with
  software rendering passed the plugin-bench gate (9 checks, none failed: all
  21 controls it can measure move the picture), and the twelve presets were
  written on first launch and recall exactly. That says
  nothing about speed or about a real GPU driver.
- **The Amiga isn't in the OpenFX build.** Its HAM encoder and field clock
  are wired into the FFGL chain only; the OpenFX Console list stops at the
  PlayStation.
- **The OpenFX build renders and proves itself through ofxprobe** (identity
  at Mix 0 is exact, presets render byte-identically to hand-set values,
  every output pixel is palette-legal). In Resolve it's only been a Fusion
  tool: v1.1.1's Fusion fix rendered there in a render job, in Resolve Studio
  21.1 (2026-10-04). The Edit and Color pages, Vegas, Nuke and Natron have
  never seen it.
- **The Windows build has never been run outside the Arena gate above.** It
  compiles: the tag-triggered release workflow builds the FFGL DLL and the
  OpenFX bundle on `windows-latest`, packages an NSIS installer, and every
  release since v0.1.0 has shipped all three. Apart from the DLL in that
  gate, nobody has loaded any of them into a Windows host.
- **The universal macOS build has been built and `lipo`-verified, but never
  run on an Intel machine.**

<!-- attributions:start -->
This project is built on other people's work — see [ATTRIBUTIONS.md](ATTRIBUTIONS.md).
<!-- attributions:end -->

## Licence

MIT — see [LICENSE](LICENSE).

Built on the [Resolume FFGL SDK](https://github.com/resolume/ffgl).
