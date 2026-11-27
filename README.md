# CleanFeed — Zero-Latency Feedback Suppressor (VST3 + AU)

![build](https://github.com/ShurikPsyh/CleanFeed/actions/workflows/build.yml/badge.svg)

Removes acoustic feedback from a live microphone in real time.
Zero latency, three processing modes, self-maintaining notch bank.

---

## Modes

| Mode | What it does | When to use |
|---|---|---|
| **Notch** | Up to 12 narrow notches (≈1/13 octave). Music is left untouched. | Default — transparent, surgical |
| **Broadband** | Automatic gain reduction of the whole signal (−6…−16 dB) while feedback is present. | Difficult rooms, unknown mics, “can’t fail” safety |
| **Hybrid** | Notches **plus** a half-depth broadband safety net. | Worst-case live situations |

Measured on the built plugin with a 1 kHz howl and three music tones:

| Mode | howl @1 kHz | music @440/554/660 |
|---|---|---|
| Notch | **−50.4 dB** | −0.03 / −0.07 / −0.16 dB |
| Broadband | −15.0 dB | −15.0 / −15.0 / −15.0 dB |
| Hybrid | −57.5 dB | −7.5 dB |

---

## Controls

| Control | Purpose |
|---|---|
| **Sensitivity (dB)** | Per-tier prominence threshold, in dB: **SOFT 2…24**, **HARD 0…16**, **STATIC 0…16**. Larger dB = less sensitive. The 95–500 Hz band needs 25 % more, the 2–18 kHz band 30 % less. |
| **Depth (%)** | 0 % = notches cut nothing, 100 % = full depth. Applies to every notch type. |
| **Hold** | How long a notch is kept after its peak disappears — **5 min … 10 h**, logarithmic, editable by typing (default 30 min). |
| **Output** | Manual trim, ±12 dB, to correct the overall level. |
| **50 Hz** | Dedicated notch at 50 Hz (mains hum), Q 20. |
| **HP 100 Hz** | 4th-order high-pass (24 dB/oct), applied **before** the notch chain. Disables the 50 Hz notch while on. |
| **Lock notches** | Freezes every notch currently in the bank; free slots keep working. Individual locks in the notch list can be released one by one. |
| **Clear hard / Clear static** | Separate resets; soft notches are never cleared. |
| **Mode** | Notch / Broadband / Hybrid. |
| **Bypass** | Disables processing (analysis keeps running). |
| **NOTCHES** | Opens the live notch list (hard → static → soft): frequency can be typed or dragged, each row has its own lock. |
| **BROADBAND** | Shows the limiter controls: threshold (−24…0 dB), attack (0…100 ms), release (40…1000 ms), with a transfer curve. |

There is **no width knob**: the notch width is automatic (see below).

---

## How it works

```
Input ──► [ adaptive notch bank ×12 ] ──► [ broadband gain ] ──► [ limiter ] ──► Output
                 ▲
                 │ frequency / Q / depth
           [ 2048-pt FFT every 128 samples = 2.7 ms ]
```

## Two-tier suppression

| Tier | Count | Depth | Width | Timing |
|---|---|---|---|---|
| **Soft** | 6 | ≤ 2.5 dB | Q ≈ 5 (≈1/7 octave) | instant (≈9 ms), hold 100 ms, release 250 ms |
| **Hard** | **8** dedicated slots | −10…−60 dB, **adaptive** | Q ≈ 13 (≈1/13 octave) | ~50 ms depth ramp |
| **Static** | **8** dedicated slots | **×0.65 of a hard notch** | Q ≈ 13 | fires after **1.5 s** |

The soft bank is always running and tracks the six strongest peaks. Being
shallow (−2.5 dB) it barely touches phase, so it can be fast and very sensitive.

**Armed cascade.** While the soft notch tracks a peak it also keeps refining
that peak's frequency, so by the time the hard stage has to fire, the exact
frequency and width are already prepared. The hard notch is placed on that
*armed* frequency — not on a fresh single-frame estimate — and only when the
peak is still above **−16 dBFS** with the soft notch saturated.

Measured on a sudden 0.30 howl: soft notch at **9 ms**, hard notch at **23 ms**,
output quiet at **52 ms**.

Analysis now runs every **64 samples (1.3 ms)** instead of 128.

**Static (third) tier.** A tone that holds the same frequency for **1.5 seconds**
with a steady level is a resonance, not music. Before acting, the detector looks
for **overtones** (2f…8f) and **sub-harmonics** (f/2…f/4): if any of them stands
more than 6 dB above its neighbourhood the tone is treated as a useful signal
and left completely alone. Otherwise a notch is locked at that frequency with
**65 % of the hard depth** — enough to kill a drone without the full bite.

It is deliberately sensitive: the trigger uses the soft threshold, gaps up to
0.8 s are tolerated (the soft tier's own notching can briefly dip the hum), and
the harmonic test ignores window leakage. A steady 120 Hz hum at −34 dBFS is
notched by −36 dB.

Verified: a pure tone gets ~−36 dB, the same tone with overtones gets 0 dB.

The harmonic test is also applied to the soft tier, so musical notes never get a
soft notch either — measured music loss is **+0.6 dB**.

**Detection.** Every 1.3 ms the input spectrum is compared with a locally
smoothed baseline. Candidates must be narrow peaks above the sensitivity
threshold *and* either:
* be very loud (> −12 dBFS) for 2 frames, or
* be extremely loud (> −6 dBFS) — accepted on the very first frame, or
* grow for ≥ 24 frames (≈64 ms — longer than the analysis window itself, so a
  note’s attack cannot fake it), or
* be held by a soft notch that is already saturated while still above
  −20 dBFS (the cascade above), or
* already be notched.

Measured on a sudden 0.6-amplitude howl: the notch is assigned after
**20 ms** and the output is suppressed after **45 ms**.

Distortion harmonics (exact integer multiples in the same frame) are ignored.

**Automatic width.** Each notch starts at ≈1/13 octave (Q ≈ 13), which a sweep
showed is the narrowest value that still covers the unstable band of a real
loop. A servo creeps it narrower while the peak stays down (up to Q 16) and
widens it (down to Q 6) the moment the peak grows back.

**Depth ramp.** A new notch does not slam on: its depth ramps from 0 to full
over **~50 ms**, so the gain reduction is smooth and click-free. Release is
much slower (~4 s).

**Adaptive depth.** A notch starts at 45 % of the configured depth and is
deepened only while the offending peak is still well above the level gate.
Measured on a loop with 2.5 dB of excess gain the notch settles at **−38 dB**
instead of −55 dB — same suppression, less phase colouration. A loop with
8.5 dB of excess still drives it to −55 dB, and an extreme 14 dB of excess is
still suppressed completely (the notch widens down to Q ≈ 4).

**Self-maintenance.**
* A peak just outside a notch is the loop escaping through the skirt — the
  notch is **widened to cover both** instead of adding a second one, which
  prevents two notches from chasing each other forever.
* A notch whose peak has been absent for the **Hold** time (1…30 min, default
  5) then slowly fades its depth over ~4 s and is freed. If the howl returns
  meanwhile, depth is restored in ~50 ms, so the bank needs no manual “Clear”
  during a normal session.
* Notches that were never backed by loud/growing evidence and stay quiet for
  8 s are released (they were holding a musical tone).

**Level compensation.** Makeup gain sits *inside* the acoustic loop, so boosting
it feeds the howl back — and it would also undo deliberate notching (hum, drones,
static tones). The automatic compensation is therefore gated: it only moves when
**no notch of any tier is active and no feedback has been seen for 5 s**, is
capped at **+6 dB** and collapses within ~100 ms when feedback returns. The
**Output** knob (manual, ±12 dB) is the direct way to trim level.

**Safety.** A fast peak limiter at −1 dBFS catches anything that slips through.

The audio path is purely causal IIR → **zero latency**.

---

## Interface

Extra switches below the mode row: **Lock notches**, **HP 100 Hz**, and the two
resets **Clear hard** / **Clear static** (the soft bank is never wiped).

Vintage test-gear styling: brushed charcoal panel with corner screws, ivory
knobs with amber pointers, phosphor-green spectrum. Three large knobs (Depth,
Hold, Output), a row of SOFT / HARD / STATIC sensitivity faders, then a **large
labelled spectrum display** (40 Hz … 16 kHz) showing the live input curve with a
dB scale and frequency ticks (50, 100, 250, 500, 1k, 2k, 5k, 10k). Active notches
are marked as vertical lines: **red** = hard, **orange** = static, **blue** = soft.
Above the plot: the detection LED, tier counts and input level.

The window is 700 × 470 px; `assets/CleanFeed-UI.svg` is a preview.

## Performance

Benchmarked on Apple silicon: **69× real time** for stereo at 48 kHz with
active notches, i.e. ≈1.4 % of one core.

## Verified performance

`./scripts/test-dsp.sh` simulates an acoustic loop (mic → amp → speaker →
room → mic) and checks every scenario:

| Scenario | Result |
|---|---|
| Single howl @ 1000 Hz, Notch | **−73.6 dB**, notch 987 Hz Q11 |
| Two modes @ 960 + 2400 Hz, Hybrid | **−90.5 dB** |
| Howl @ 960 Hz, Broadband | **−98.7 dB** |
| Low howl @ 200 Hz, Notch | **−74.6 dB**, notch 199 Hz |
| Howl drifting 960 → 2880 Hz | **−73.8 dB**, 2 notches |
| Music + feedback @ 1200 Hz | music **−0.0 dB**, one notch at 1182 Hz |
| Howl stops (Hold = 6 s) | **all notches released** automatically |
| Howl stops, 3 s silence, Hold 5 min | notch **kept** (no re-ignition) |

---

## Download

Pre-built binaries are produced by the CI workflow on every push:

**[→ Latest build artifacts](https://github.com/ShurikPsyh/CleanFeed/actions/workflows/build.yml)**

| Artifact | Contents |
|---|---|
| `CleanFeed-macOS` | `CleanFeed.vst3` + `CleanFeed.component` (universal) |
| `CleanFeed-Windows` | `CleanFeed.vst3` (x86_64) |

Open the newest green run → **Artifacts** → download the ZIP.

## Platform support

| Platform | Formats | How to build |
|---|---|---|
| macOS | **VST3 + AU** | `./scripts/build.sh /path/to/JUCE` |
| Windows | **VST3** | `scripts\build-windows.bat C:\path\to\JUCE` |
| Both | — | GitHub Actions workflow `.github/workflows/build.yml` |

A Windows binary must be produced on Windows (or by the bundled CI workflow) —
JUCE's VST3 wrapper cannot be cross-compiled from macOS.

On macOS the bundle is stripped and ad-hoc signed after linking (≈18 % smaller,
4.0 MB instead of 4.9 MB). On Windows CMake produces
`Build\CleanFeed_artefacts\Release\VST3\CleanFeed.vst3`, which
`scripts\install-windows.bat` copies into `C:\Program Files\Common Files\VST3`.

## Project layout

```
CleanFeed/
├── Source/
│   ├── DSP/FeedbackSuppressor.h   # FFT detector, notch bank, servos, modes
│   ├── PluginProcessor.*          # JUCE processor (4 parameters)
│   └── PluginEditor.*             # minimal UI
├── tests/feedback_test.cpp        # offline acoustic-loop simulation
├── scripts/
│   ├── build.sh                   # build VST3 + AU
│   ├── install-macos.sh           # install into /Library/Audio/Plug-Ins
│   ├── build-and-install.sh
│   └── test-dsp.sh                # run the DSP verification
├── resources/                     # VST3/AU metadata
└── CMakeLists.txt
```

---

## Build

Requires JUCE (8 or newer) and CMake 3.22+.

```bash
./scripts/build.sh /path/to/JUCE        # → Build/CleanFeed_artefacts/Release/
./scripts/install-macos.sh              # → /Library/Audio/Plug-Ins/*
./scripts/test-dsp.sh                   # verify the DSP
```

Verify the AU with Apple’s tool:

```bash
auval -v aufx ClnF CfAu
```
