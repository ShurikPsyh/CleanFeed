# CleanFeed — Zero-Latency Feedback Suppressor (VST3 + AU)

![build](https://github.com/ShurikPsyh/CleanFeed/actions/workflows/build.yml/badge.svg)

Removes acoustic feedback from a live microphone in real time: an adaptive notch bank
(Soft / Hard / Static / Fast tiers), a broadband safety duck and limiter, all in a purely
causal IIR path — zero latency. Three processing modes: Notch, Duck, Hybrid.

> **4.0** — one live profile (the Studio/LIVE toggle is gone); redesigned UI (SAFETY
> modes, exact-response notch bells, Hz field, graph click / double-click add, selected
> notch strip with manual Q/depth); SENS on a 72 dB scale; `Q` manual down to 1.0.
> Code is on `main`, no release is published yet; installer artifacts are attached to
> the latest CI run.

---

## Modes

| Mode | What it does | When to use |
|---|---|---|
| **Notch** | Notch bank only — no broadband duck. Hard/static notches plus dynamic soft; fast notches become available after the first CAPTURE. | Transparent, surgical; stages where broadband ducking is unwanted |
| **Duck** | Broadband gain reduction (duck) while feedback is present, plus the limiter. The Hard/Static notch bank is bypassed; Soft/Fast dynamic notches still run. | Difficult rooms, unknown mics, “can’t fail” safety |
| **Hybrid** (default) | Notches **plus** broadband safety (duck + limiter). | Live sound; default |

The mode is selected in the **SAFETY** panel (NOTCH / DUCK / HYBRID). In Hybrid the
duck is active and disabled during CAPTURE; in Duck mode it is available whenever not
capturing. The limiter runs in Duck and Hybrid (off during CAPTURE); in Notch mode only
the safety limiter remains.

Duck is a **safety fallback, not a continuous compressor**: it engages for ~0.9 s after
a confirmed feedback event whose level is above DUCK THR, then releases. In Hybrid the
hard/static notches normally do the work, so the duck dip can be brief and masked by the
notch; in Duck mode the hard/static bank is bypassed, so duck becomes the main defence.

---

## Controls

| Control | Range / default | Purpose |
|---|---|---|
| **SENS** (SOFT / HARD / STATIC / FAST) | 0…100 % each; defaults 80 / 92 / 93 / 94; **0 % = OFF** | Per-tier sensitivity: **more % = more sensitive** (left = less, right = more). 1–100 % maps linearly to 71.3–0 dB threshold, so **5 % ≈ 68 dB (nearly off)**. Band scaling: low band (95–500 Hz) ×0.90, elsewhere ×1.0. |
| **DEPTH** | 0…100 %, default 90 % | Notch depth at the centre. At 100 %: Hard/Fast −18 dB, Static ×0.65 (−11.7 dB), Soft −2.5 dB. 0 % = no cut. |
| **HOLD** | 5 min … 10 h, logarithmic, default 30 min | How long a notch is kept after its peak disappears. |
| **OUTPUT** | ±12 dB | Manual output trim. |
| **MIX** | 0…100 %, default 100 % | Dry/processed blend (smoothed); does not affect detection. |
| **50 Hz** | on/off | Fixed 50 Hz notch at −44 dB, independent of DEPTH. Disabled while HP 100 Hz is on. |
| **HP 100 Hz** | on/off | 4th-order high-pass (24 dB/oct) before the chain. |
| **Lock** | on/off | Freezes the Hard/Static bank in the room map; Soft and Fast always stay dynamic. Global DEPTH still scales a locked notch. Leaving CAPTURE also locks Hard/Static only. |
| **Manual** | per-notch (palm / selected strip) | User-owned notch: frequency, Q and absolute depth never move, repeat or release on their own; static promotion is off. Touching FREQ / Q / DEPTH in the selected strip switches the notch to Manual. |
| **Clear hard / Clear static** | — | Separate resets; soft notches are never cleared. |
| **Mode** | Notch / Duck / Hybrid (in the SAFETY panel) | Default Hybrid. |
| **SMART** | on/off, **default on** | Harmonic / music gate, applied first to every tier: current harmonic series + remembered fundamentals. Off = comparison / ring-out mode (CAPTURE bypasses the gate anyway). |
| **CAPTURE** | on/off | Hard-only ring-out: soft/fast/static, duck and the user limiter are off during capture; the hard bank is locked on exit. |
| **Bypass** | on/off | Disables processing; analysis keeps running. |

---

## How it works

Signal path (per channel):

```
Input → HP 100 Hz → 50 Hz notch → Soft ×8 → Fast ×6 → Hard ×12 / Static ×12
      → makeup → limiter + duck → safety limiter (~−1 dBFS) → MIX → Output
```

Analysis: 4096-point FFT every 64 samples (1.3 ms at 48 kHz). Candidates are peaks
above the tier threshold and above a locally smoothed floor. **SMART runs first (on
by default)**: a candidate belonging to a harmonic series or to a remembered musical
fundamental is excluded from every tier (soft/fast/hard/static) before any other
check; CAPTURE and SMART off bypass this gate. **Isolation** is then a base requirement:
soft/static and the steady hard path need the peak about 15 dB above the strongest
other peak within ±1 octave; fast uses 8 dB. The steady hard
path also accepts a loud peak (above programme +3 dB and an absolute floor); growth
and loudness evidence can act without isolation, but `expGrow` (fast rise) requires
isolation. The HARD threshold gates every hard path. After start-up or a long break
the programme level warms up for ~0.25 s, and the very-loud / urgent gates have
absolute floors (−34 / −30 dBFS), so quiet speech peaks are not treated as howls.

### Tiers

| Tier | Slots | Depth at DEPTH 100 % | Width | Behaviour |
|---|---|---|---|---|
| **Soft** | 8 | ≤ −2.5 dB (scaled by DEPTH) | Q ≈ 5 (manual 1–12) | ~10 ms attack, 100 ms hold, 600 ms release; always active; never locked; isolated peaks only; off during CAPTURE |
| **Hard** | 12 | −18 dB (default DEPTH 90 % → −16.2 dB) | Q ≈ 13, automatic (manual 1–20) | ~50 ms depth ramp, ~4 s release; created in CAPTURE and while playing; repeat detection adds −6 dB, at most twice → max −30 dB |
| **Static** | 12 | ×0.65 of Hard (−11.7 dB) | Q ≈ 13, automatic (manual 1–20) | soft saturated for ≥0.8 s, or caught → released → caught within 3 s; can be promoted to Hard; repeats apply |
| **Fast** | 6 | −18 dB | Q 20–40 above ~600 Hz; bandwidth ≥ ~15 Hz below (Q ≈ 12–13 at 180–200 Hz); manual 1–45 | 8 ms attack, 1 s release; after first CAPTURE; may sit on top of a frozen notch when the peak is strong |

Notes:

- **Hard** is the main path and the one filled during CAPTURE. **Static** is a gentler
  fallback for recurring resonances; when the peak is re-confirmed it moves to Hard.
- **Isolation** is checked in every tier (except CAPTURE): soft/static/fast need the
  peak to stand out in its octave; the steady hard path needs isolation or loudness,
  while growing/loud howls are caught without it; `expGrow` requires isolation.
- **CAPTURE is hard-only**: soft/fast/static, duck and the user limiter are off while
  capturing; all room modes go into the hard bank and are locked on exit. A mode that
  returns a **third time** (or a peak just beside it) also **widens its bell**
  (Q × 0.70, floor 4), so the loop cannot slip past the skirts.
- **Fast** is the emergency layer: the only tier that can act on top of a locked bank.
- The **50 Hz** notch is separate (−44 dB) and independent of DEPTH.
- Hard/Static notches can be locked individually; a **manual** (palm) notch is
  user-owned: its frequency, Q and absolute depth never move, repeat or release on
  their own, and its slot is never taken over.
- **Lock** freezes Hard/Static only; Soft and Fast always stay dynamic. Leaving CAPTURE
  also locks Hard/Static only.
- Release: an absent notch fades after HOLD. A peak just outside a notch widens it
  instead of spawning a second notch; notches that converge are merged.
- **SMART** is on by default and is the only music check: it runs before every other
  tier decision (current harmonic series + remembered fundamentals). Turn it off for
  comparison or ring-out; CAPTURE always bypasses it. It is not perfect yet on
  saturated / distorted sources (rock vocal, distorted guitar can still get hard
  notches); tuning continues.

**Makeup gain.** Automatic loudness compensation is capped at +6 dB and only moves
when no notch is active and no feedback has been seen for ~5 s; it collapses otherwise.
OUTPUT is the manual trim.

**Safety.** A safety limiter at ~−1 dBFS catches anything that slips through.

---

## Interface

Vintage test-gear styling: charcoal panel, corner screws, ivory knobs with amber
pointers, phosphor-green spectrum.

- **Buttons (left):** SENS, SAFETY, NOTCHES, SMART, CAPTURE.
- **Knobs:** DEPTH, HOLD, OUTPUT, MIX.
- **SENS panel:** SOFT / HARD / STATIC / FAST sensitivity faders — left = less, right = more; 0 % = OFF; 1–100 % linear to the dB threshold.
- **SAFETY panel:** MODE (NOTCH / DUCK / HYBRID) + limiter THRESH (−24…0 dB, default
  0 = off) / ATTACK (0…100 ms, default 10) / RELEASE (40…1000 ms, default 200), DUCK THR
  (−60…0 dB, default −40) / DUCK DEPTH (0…18 dB, default 12), transfer graph. Controls
  that are inactive for the current mode / CAPTURE are dimmed; a hint shows “safety
  off” (Notch) or “CAPTURE: hard only”. In Duck and Hybrid both limiter and duck are
  active unless capturing.
- **Notch table:** fixed 38 rows (hard → static → soft → fast), **numbered in list order**
  (1, 2, 3…). The frequency is a **number in Hz**, not a fader: a single click selects the
  row; **double-click lets you type a frequency** (Enter commits; 100 Hz … 16 kHz). Per-row
  lock (L) and palm (manual) button; rows never re-sort under the cursor. **Click the
  coloured type chip to switch that notch on/off** (off rows are dimmed). Click a row /
  its number / Hz / lock / palm to **select** it (amber highlight).
- **Selected-notch strip** (under the spectrum, when NOTCHES is open): **“SELECTED n / N”**
  with **< >** arrows to step to the previous / next notch (wrap-around; the list scrolls
  to it), FREQ (100 Hz … 16 kHz), Q (**1.0**…20 Hard/Static, **1.0**…12 Soft, **1.0**…45
  Fast), DEPTH (0…−36 dB; Soft 0…−12 dB), and buttons **ON/OFF**, **MANUAL**, **LOCK**.
  Q = 1.0 is available on manual notches; the automatic Q servo keeps its own floor.
  Manual is user-owned (absolute depth, no auto moves/repeats/release); Lock freezes the
  notch in the room map while global DEPTH still scales it; Fast can only be switched or
  re-Q'd; Soft cannot be locked.
- **Spectrum:** 40 Hz … 16 kHz, live input curve, **0 … −50 dB** scale and frequency ticks.
  Notches are drawn as the **exact magnitude response of the real biquad notch**
  (including the dry/wet mix that sets the depth), not a stylised Gaussian: x = log
  frequency, y = attenuation in dB. Width and depth therefore match the filter
  (red = Hard, amber = Static, blue = Soft, green = Fast); selected is brighter and
  thicker, off / non-applied notches are dimmed. Soft is lifted slightly (minimum
  3.5 dB visual depth) and drawn brighter so the shallow tier stays visible; there are
  still no Q labels — the response shape shows Q. **Click a notch on the graph to select
  it** (the list opens and scrolls to it); click empty graph to deselect; **double-click
  empty graph to add a manual Hard notch at that frequency** (free Hard slot, up to 12;
  current hard depth and default Q; edit it immediately in the strip). Added notches are
  user-owned (Manual) and never move or release on their own.
- **SAFETY button** flashes green while the duck works and red while the limiter
  works (~3 Hz), including while the panel is open.
- Window: 700 × 570 px; opens to 1000 px wide for the notch list (+94 px for the
  selected-notch strip), taller with the SENS / SAFETY panels.

---

## Verified performance (4.0)

`./scripts/test-dsp.sh` builds and runs the offline acoustic-loop simulation once
(single live profile; Studio was removed in 4.0). 18 scenarios; all pass.
Suppression = RMS reduction vs. bypass; default DEPTH 90 %.

| Scenario | Result |
|---|---|
| Single howl @ 1000 Hz, Notch | **+73.7 dB** (notch ~987 Hz, Q8) |
| Two modes @ 960 + 2400 Hz, Hybrid | **+73.8 dB** |
| Broadband howl @ 960 Hz | **+30.9 dB** (Duck mode) |
| Low howl @ 200 Hz, Notch | **+74.6 dB** (notch ~199 Hz) |
| Drifting howl 960 → 2880 Hz | **+73.8 dB** (2 notches) |
| Music + feedback @ 1200 Hz, SMART on | music **+0.4 dB**; one Hard notch (1184 Hz) |
| Music + feedback @ 1200 Hz, SMART off | music **+0.4 dB**; one Hard notch (1184 Hz) |
| Loud clipped howl @ 1000 Hz, SMART on | **+78.5 dB** (hard notch ~994 Hz; the harmonic gate does not block a real howl) |
| Automatic width after 6 s | Q ≥ 7, BW < 150 Hz (987 Hz, Q8, 123.4 Hz) |
| Self-cleaning (Hold 6 s) | all notches released |
| Static-only (Hard/Fast OFF) | **+73.6 dB** (hard=0, static=1) |
| Fast-only (capture armed, Hard/Static OFF) | **+56.3 dB** (fastPeak=3) |
| CAPTURE @ 1000 Hz → new howl @ 3000 Hz | **+73.6 dB** (hard=3; soft/static off); capture notch at 987 Hz stays locked |
| Lock on at 1 s, howl stops at 2 s | soft notch released; Lock does not freeze Soft |
| Hybrid duck @ 960 Hz | **+73.8 dB**; peak duck reduction **12.0 dB**; CAPTURE: 0.0 dB (duck off); limiter 0 at default THRESH |
| Per-notch switch: hard notch OFF at 1.5 s | cut released — suppression drops to +2.7 dB (howl returns) |
| Manual Q / depth on a hard notch | snapshot: manual=1, Q=1.0, depth=−6.0 dB; suppression +74.2 dB |
| Manual notch added by hand (1800 Hz) | manual=1, enabled=1; notch at 1800 Hz (Q13), suppression +73.9 dB |

Earlier measurement on Apple silicon (stereo, 48 kHz): ≈69× real time (~1.4 % of one
core); not re-measured for 4.0.

---

## Build

Requires JUCE 9.0.6 and CMake 3.22+.

**macOS (VST3 + AU):**

```bash
./scripts/build.sh /path/to/JUCE          # native build → Build/
./scripts/install-macos.sh                # ditto install into /Library/Audio/Plug-Ins
auval -v aufx ClnF Shrk                   # verify AU
```

Universal build (arm64 + x86_64):

```bash
cmake -B Build-Universal -DJUCE_PATH=/path/to/JUCE -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build Build-Universal --config Release -j 8
CLEANFEED_ART="$PWD/Build-Universal/CleanFeed_artefacts/Release" ./scripts/install-macos.sh
```

The AU lives in the root-owned `Components` folder; `install-macos.sh` uses `ditto`
so the bundle is updated in place without `rm -rf`.

Package for testers (universal `.pkg` + zip in `dist/`):

```bash
JUCE_PATH=/path/to/JUCE ./scripts/package-macos.sh
# → dist/CleanFeed-4.0-macOS.pkg, dist/CleanFeed-4.0-macOS-VST3-AU.zip
```

**Windows (VST3 only, x86_64):**

```bat
scripts\build-windows.bat C:\path\to\JUCE
scripts\install-windows.bat
```

A Windows binary must be built on Windows (or by CI); JUCE's VST3 wrapper cannot be
cross-compiled from macOS. macOS bundles are stripped and ad-hoc signed after linking.
CI also builds the Windows installer:

```powershell
choco install innosetup -y
& "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" "/DAppVersion=4.0" "packaging\windows\CleanFeed.iss"
# → dist/CleanFeed-4.0-Windows-Setup.exe
```

## Download / test builds

**4.0 is not published as a GitHub release** (deliberately — it is still being tested).
The code is on `main`; CI (`.github/workflows/build.yml`) runs on every push and attaches
the installers to the latest run → **Actions → build → Artifacts**:

- **CleanFeed-4.0-macOS.pkg** — universal VST3 + AU installer (arm64 + x86_64)
- **CleanFeed-4.0-macOS-VST3-AU.zip** — same bundles, manual install
- **CleanFeed-4.0-Windows-Setup.exe** — Windows VST3 installer (64-bit Setup + x64 loader)
- **CleanFeed-4.0-Windows-Setup-NoLoader.zip** — fallback installer; extract and run
  `Setup.exe` (no Setup Loader, nothing copied to / executed from `%TEMP%`)
- **CleanFeed-4.0-Windows-VST3.zip** — VST3 folder + `Install.bat` + README, manual install

The packages are unsigned test builds: macOS may ask for right-click → Open / Privacy &
Security permission; Windows SmartScreen shows “unknown publisher” (More info → Run
anyway). Old releases (last: v3.6.0) and existing tags are untouched.

**Windows Error 267 (“The directory name is invalid”) in Setup:** the Inno Setup loader
copies its engine to `%TEMP%` and runs it; some security policies, antivirus or
redirected/broken TEMP dirs block that. The standard installer now uses a 64-bit loader;
if it still reports Error 267, use `CleanFeed-4.0-Windows-Setup-NoLoader.zip` (extract
all files to a local folder, run `Setup.exe` — nothing is copied to/executed from TEMP),
or the VST3 zip (`Install.bat` → Run as administrator, or copy the `CleanFeed.vst3`
folder to `C:\Program Files\Common Files\VST3\`). Also try copying the installer to
`C:\` and running as administrator. CI silently installs both the standard and NoLoader
builds on a clean Windows runner and verifies the installed VST3.

## Project layout

```
CleanFeed/
├── Source/DSP/FeedbackSuppressor.h   # FFT detector, notch bank, servos, modes
├── Source/PluginProcessor.*          # parameters, state, processing
├── Source/PluginEditor.*             # UI: panels, notch list, spectrum
├── tests/feedback_test.cpp           # offline acoustic-loop simulation
├── tools/                            # analyze.cpp, screenshot.cpp, diag/
├── scripts/                          # build/install/package macOS, build-windows.bat, test-dsp.sh
├── packaging/windows/                # Inno Setup script + README for the Windows installer
├── resources/, assets/               # plugin metadata, UI preview
└── CMakeLists.txt
```
