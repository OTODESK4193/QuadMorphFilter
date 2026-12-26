# Quad Morph Filter

![Release](https://img.shields.io/badge/release-v2.0.0-blue)
![License](https://img.shields.io/badge/license-AGPLv3-green)
![JUCE](https://img.shields.io/badge/JUCE-9.0.4-blue)
![Platform](https://img.shields.io/badge/platform-Windows%2064bit-lightgrey)
![Downloads](https://img.shields.io/github/downloads/OTODESK4193/QuadMorphFilter/total.svg)

---

## ⚠️ **IMPORTANT: Audio Safety Notice**

> **This plugin can generate LOUD audio output. HEARING PROTECTION IS YOUR RESPONSIBILITY.**
>
> * Always monitor output levels carefully when using speakers or headphones
> * Start with LOW volume and gradually increase
> * **NEVER wear headphones at maximum volume**
> * Take regular breaks during extended use
> * Prolonged exposure to loud sound (≥85 dB SPL) causes permanent hearing loss
> * By using this plugin, you assume FULL responsibility for your hearing safety and equipment protection
>
> **For detailed safety information, see the [Disclaimer](#%EF%B8%8F-disclaimer) section.**

---

<img src="Source/Assets/Main_Filter.jpg" width="820">

<sub>FILTER tab — the four-filter matrix, the combined response curve and the XY morph pad.</sub>

## Overview

**Quad Morph Filter** is a high-performance, open-source VST3 and Standalone plugin featuring **28 ZDF/TPT filter algorithms** morphed in real time via an intuitive XY pad. Built on **JUCE 9.0.4** (C++20), V2.0.0 completes a full DSP re-audit of every single filter model, introduces a studio-grade **Hybrid ADAA1 Clipper + True-Peak Lookahead Limiter**, unifies the **5-LFO / 19-waveform modulation engine**, adds the WCAG-audited **Ableton Light** default theme, and achieves **zero project `/W4` compiler warnings**.

## 🎬 Demo Videos

<p align="center">
  <b>V2.0.0 Teaser</b><br>
  <a href="https://youtu.be/UYXWA0zJOyM">
    <img src="https://img.youtube.com/vi/UYXWA0zJOyM/maxresdefault.jpg"
         alt="Quad Morph Filter V2.0.0 - Teaser" width="640" height="360">
  </a>
</p>

<p align="center">
  <b>Introduction (概要編)</b><br>
  <a href="https://youtu.be/DlfUTYyS-48">
    <img src="https://img.youtube.com/vi/DlfUTYyS-48/maxresdefault.jpg"
         alt="Quad Morph Filter - Introduction" width="640" height="360">
  </a>
</p>

<p align="center">
  <b>Advanced Techniques (応用編)</b><br>
  <a href="https://youtu.be/du0M7cGGnPc">
    <img src="https://img.youtube.com/vi/du0M7cGGnPc/maxresdefault.jpg"
         alt="Quad Morph Filter - Advanced Techniques" width="640" height="360">
  </a>
</p>

## Key Features

### 🎛️ 28 Re-Audited Filter Models (V2.0.0)

Every model across all 6 DSP categories has been mathematically audited and upgraded for musicality, numerical stability, and visualizer parity:

* **SVF & Nonlinear (9 models):** Clean SVF (Vicanek-TPT matched LP + unity BP), Oberheim SEM (ZDF-NR CA3080 OTA), Bitcrush/SRR (TPDF dither + soft clock-edge), Comb Filter (cubic Lagrange FIR + damping), MS-20 (true ZDF-TPT Korg35 + diode NR + DC blocker), Wavefolder (2nd-order ADAA `sin`), CS-80 (IG00156 ZDF-NR), EDP Wasp (C¹ asymmetric CMOS ZDF-NR + DC blocker), Waveguide Mesh (cubic Lagrange FIR + detuned stages + HF damping).
* **Ladder (5 models):** Moog Ladder V2 (continuous 4-stage tanh NR + bass comp + deterministic noise seed), TB-303 Diode V2 (coupled 18 nF/33 nF Thomas ZDF + 160 Hz FB HPF + Accent), CEM3320 (symmetric OTA ZDF-NR), SSM2040 (alternating asymmetric ZDF-NR), Roland Jupiter IR3109 (wide-headroom ZDF-NR + bass comp 0.55).
* **Analog Emulation (4 models):** Formant / Vowel (4-band Klatt + VTL scaling: Female/Male/Child/Monster), Vactrol LPG (Buchla 292 Both/LP/VCA + 2-stage CdS decay), Modal Resonator (8 unity-peak bands + Nyquist fade + mono-safe stereo spread), Nyquist Anti-alias (ascending-Q Butterworth brickwall up to 96 dB/oct, Clean/Warm/Bright).
* **Digital Precision (4 models):** Butterworth (Vicanek-TPT matched LP + unity BP), Chebyshev Type I (ascending-Q, `Q ≤ 18`), Bessel-Thomson (exact Durand-Kerner `-3 dB` poles morphing to Butterworth), Elliptic / Cauer (distributed stopband zeros mirrored for LP/HP).
* **Spectral (5 models):** All-Pass Phaser (closed-form ZDF + `+FB/-FB/Warm/Wide`), Disperser / Kilo All-Pass (flat `0 dB` phase dispersion + per-sample smoothing), Bode Frequency Shifter (Niemitalo 2nd-order Hilbert pair, `> 40 dB` SSB rejection, `0 Hz` deadzone snap, 3.5 Hz FB DC blocker), Z-Plane 2D Morph (4 selectable maps: Vocal/Brass/Glass/Sub-Air + log-domain interp), Phased Array (closed-form ZDF-NR + normalized taps + `Blend/Wide/Wet/WideWet`).
* **Experimental (1 model):** FDN Reverb (8-line cubic-Lagrange FDN, normalized 8×8 FWHT + Ambience-style time-varying Givens unitary rotation, SR-invariant damping, stereo-orthogonal output, energy-normalized input).

### 🌊 Real-Time XY Morphing Engine

* **4-Filter Simultaneous Blending:** Morph up to 4 filters simultaneously with automatic latency alignment (all active filters pinned to the maximum required OS factor + matched dry-path delay).
* **4 Morph Blend Algorithms:** **Equal Power**, **Linear**, **Smoothstep**, and **Radial**.
* **Live Frequency Response Visualizer:** Real-time curve with C¹-continuous `log1p` dB axis above 0 dB, shared DSP tables (`FormantTable`, `BesselTable`, `ZPlaneMaps`), and honest dispersion guide ticks for Model 11.
* **Cutoff Algo + XY Depth:** Geometric (log-domain) mapping from XY position onto cutoff and resonance (**Abs / Rel / Zone**), gated by **XY Depth** (default `0%` preserves manual sliders).

### 🎚️ Unified 5-LFO + Envelope Follower System

* **19 Waveforms unified across LFO 1–5** (single source of truth via `LfoEngine::evaluateWaveX()`, with `Recording` disabled on LFO4/5):
  - Classic: Sine, SAW, Pulse
  - Random: Random 1, Random 2, Noise, Smooth Noise (true Hermite random interpolation)
  - Geometric & Dynamic: Spirograph, Harmonic Swarm, 3D Torus Knot, Lissajous, Spiral, Star, Rose, Lemniscate, Billiard, Polygon, Attractor Orbit
  - Special (LFO 1–3): Recording (hand-drawn XY path playback with 3-pass smoothing)
* **LFO 1 (Morph) / LFO 2 (Cutoff) / LFO 3 (Reso):** Tempo sync (`8/1` → `1/64`, Dotted & Triplet), Free (`0.01–20 Hz`), Min/Max (supports inverted range), Phase, Fade-In, Per-filter Spread, 4-step quantization.
* **LFO 4 (Rate Mod):** Full 18-waveform modulation of LFO 1–3 speed (`0–4` octaves), live effective rate / note division readout including `1/32T`.
* **LFO 5 (Dry/Wet):** Unified 18-waveform Dry/Wet range modulation with wave-aware 4-step quantization.
* **Envelope Follower:** Drives Filter A cutoff with **Enable / Invert / Depth (`0–100%`) / Attack (`1–500 ms`) / Release (`1–500 ms`)** — all exposed on the **MOD** tab.

### 🔊 Hybrid Master Limiter / Clipper & Audio Safety

* **MasterLimiter (V2.0.0):** Integrated on the **CONFIG** tab with inline GR meter and live PDC latency readout:
  - **Mode:** `Limit` / `Clip` (zero-latency ADAA1 soft/hard clipper) / `Hybrid` (ADAA1 clipper → limiter)
  - **Lookahead:** `0 ms` (zero-latency) or `2 ms` (predictive lookahead with automatic PDC reporting)
  - **True Peak (4× ISP):** 16-tap sinc oversampled inter-sample peak detection
  - **Auto Release:** Program-dependent dual-stage release (`5–500 ms` manual override)
  - **Stereo Link (`0–100%`), Drive (`-12 to +24 dB`), Clip Knee (`0–100%`), Ceiling (`-36 to 0 dBFS`)**
  - Built-in NaN/Inf sanitization and hard guard rails.
* **Oversampling:** `Off / Auto / 2× / 4×` (polyphase IIR, integer-latency mode, pre-allocated in `prepareToPlay()`).

### 🎨 Pro UI & 11 Color Themes

* **Default Theme — `Ableton Light`:** Clean light-gray palette with WCAG-audited contrast across every panel, slider bar (brightness-adaptive fill text), knob, combo box, popup menu, toggle checkbox, visualizer curve, and 3-column preset browser.
* **11 Selectable Themes:** Midnight, Sakura, Ocean, Forest, Sunset, Mono, Neon, Vaporwave, Amber, Arctic, and **Ableton Light** (default).
* **Tabbed Layout:** `FILTER` / `MOD` / `CONFIG`, embedded Inter & JetBrains Mono fonts (SIL OFL 1.1), fixed-aspect resizing (`70%–160%`), 224 factory presets + user XML presets + shared favorites.

<img src="Source/Assets/Mod.jpg" width="820">

<sub>MOD tab — LFO 1–3, LFO 4 (rate modulation), LFO 5 (dry/wet), and Envelope Follower (Depth / Attack / Release / Invert).</sub>

## Presets

<img src="Source/Assets/PRESET.jpg" width="820">

<sub>The preset browser, opened from the PRESET button in the header.</sub>

**224 factory presets** are included across eleven categories (Classic Analog, Acid & Squelch, Vocal & Formant, Rhythmic & Gated, Ambient & Space, Metallic & Resonant, Lo-Fi & Digital, Motion & Morph, FX & Special, Bass & Sub, plus **24 brand-new `V2 Showcase` presets** making full use of the V2.0.0 filter models, LFO 1–5 unified waveforms, and Envelope Follower Attack/Release), alongside user XML presets stored under `Documents/OTODESK/QuadMorphFilter/Presets`.

| Header Control | Action |
|---|---|
| ◀ ▶ | Step through factory presets (wraps at both ends) |
| PRESET | Open / close the 3-column browser (All / Factory / User / Favorites) |
| RANDOM | Musically constrained patch generator (levels never randomized) |
| RESET | Restore defaults behind a confirmation dialog (`colorTheme` preserved) |

## Filter Models Guide

| # | Name | Category | Type / Mode | Slope / Control | Key Characteristics |
|---|---|---|---|---|---|
| 0 | Clean SVF | SVF | LP / BP / HP / Notch | 12/24/48/96 dB | Vicanek-TPT matched LP, unity-peak BP, AGC bypassed |
| 1 | Moog Ladder | Ladder | LP / BP / HP | 12/24 dB | Continuous 4-stage tanh ZDF-NR, bass comp, noise seed |
| 2 | TB-303 Diode | Ladder | LP | Accent: Off/Low/High | Coupled 18 nF/33 nF Thomas ZDF + 160 Hz FB HPF |
| 3 | SEM (Oberheim) | SVF | LP / BP / HP / Notch | 12/24 dB | Instantaneous ZDF-NR CA3080 OTA, matched LP |
| 4 | Bitcrush / SRR | SVF | Warm / Focus / Bright / Hollow | 1x/2x/4x/8x | TPDF dither, soft clock-edge, 3-bit floor, reconstruction SVF |
| 5 | Formant (Vowel) | AnalogEmulation | Female / Male / Child / Monster | Fixed | 4-band Klatt formant array with VTL scaling |
| 6 | Comb Filter | SVF | Warm / Metal / Comb / Phase | 1x/2x/4x/8x | Cubic Lagrange FIR delay + per-type LP damping |
| 7 | MS-20 | SVF | LP / BP / HP / Notch | 12/24/48/96 dB | True ZDF-TPT Korg35 Sallen-Key + diode NR + DC blocker |
| 8 | All-Pass Phaser | Spectral | +FB / -FB / Warm / Wide | 2/4/8/16 stages | Closed-form N-stage ZDF + feedback NR (Auto 2× OS) |
| 9 | Wavefolder | SVF | LP / BP / HP / Notch | 1x/2x/4x/8x folds | Double 2nd-order ADAA `sin` folding (Auto 4× OS) |
| 10 | FDN Reverb | Experimental | Dark / Mid / Air / Open | Room/Hall/Cave/Plate | 8-line cubic-Lagrange FDN, FWHT + Givens rotation |
| 11 | Phase Shift | Spectral | Lin / Log / Mirror / Rand | 2/4/8/16 stages | Flat `0 dB` Disperser APF, smooth `g`, high-Q focus |
| 12 | CEM3320 | Ladder | LP / BP / HP | 12/24 dB | Symmetric 4-stage OTA ZDF-NR (`bassComp=0.20`) |
| 13 | SSM2040 | Ladder | LP | 12/24 dB | Alternating `±0.055` bias 4-stage ZDF-NR |
| 14 | CS-80 | SVF | LP / HP | 12 dB | IG00156 damping-controlled ZDF-NR SVF, Vicanek LP |
| 15 | Roland Jupiter | Ladder | LP | 12/24 dB | IR3109 wide-headroom ZDF-NR (`driveScale=0.80`, `bassComp=0.55`) |
| 16 | EDP Wasp | SVF | LP / BP / HP / Notch | 12/24/48/96 dB | C¹ asymmetric CMOS ZDF-NR + 3.5 Hz DC blocker |
| 17 | Butterworth | DigitalPrecision | LP / BP / HP / Notch | 12/24/48/96 dB | Vicanek-TPT matched LP, unity BP, `Q ≤ 12` |
| 18 | Chebyshev | DigitalPrecision | LP / BP / HP / Notch | 12/24/48/96 dB | Ascending-Q Type I, `Q ≤ 18`, unity BP |
| 19 | Bessel | DigitalPrecision | LP / BP / HP / Notch | 12/24/48/96 dB | Exact `-3 dB` Bessel-Thomson poles morphing to Butterworth |
| 20 | Elliptic | DigitalPrecision | LP / BP / HP / Notch | 12/24/48/96 dB | Distributed Cauer stopband zeros (LP/HP mirrored) |
| 21 | Vactrol LPG | AnalogEmulation | Both / LP / VCA | Fast / Mid / Slow | Buchla 292 style 2-stage nonlinear CdS decay |
| 22 | Modal Res | AnalogEmulation | Wet / Add / Sub / Sat | Q: Low/Mid/High | 8 unity-peak bands, Nyquist fade, mono-safe stereo pan |
| 23 | Waveguide Mesh | SVF | Wet / Mix | 1x/2x/4x/8x | Cubic Lagrange FIR, stage detune, 14 kHz HF absorption |
| 24 | Bode Shifter | Spectral | Up / Down | Fixed | Niemitalo 2nd-order Hilbert SSB shifter + 3.5 Hz FB DC blocker |
| 25 | 2D Morph | Spectral | LP / BP / HP / Notch | Vocal/Brass/Glass/Sub-Air | 7-biquad log-domain bilinear morph, unity BP |
| 26 | Phased Array | Spectral | Blend / Wide / Wet / WideWet | 2/4/8/16 stages | Closed-form ZDF-NR, normalized taps, stereo polarity flip |
| 27 | Nyquist AA | AnalogEmulation | Clean / Warm / Bright | 2/4/6/8 stages | Ascending-Q Butterworth brickwall (24–96 dB/oct) |

## Technical Architecture

```
Stereo Input (L/R)
    ├─► [Dry Buffer Cache + OS Latency Delay Alignment]
    ├─► [Envelope Follower (Attack / Release / Depth / Invert)]
    ├─► [LFO Engine (LFO 1–4) + LFO 5 (Dry/Wet)]
    ├─► [Parallel 4-Filter Processing (Aligned OS: 1× / 2× / 4×)]
    │     ├── Filter A (TptFilter)
    │     ├── Filter B (TptFilter)
    │     ├── Filter C (TptFilter)
    │     └── Filter D (TptFilter)
    ├─► [Weighted Morph Sum + Dry/Wet Equal-Power Crossfade]
    ├─► [Master Output Gain (smoothed)]
    └─► [MasterLimiter: ADAA1 Clipper → 4× ISP Lookahead Limiter]
          └─► Stereo Output (L/R)
```

### Real-Time Safety & Stability

* **Zero audio-thread heap allocations** across `Source/DSP/` and `processBlock()` (verified statically; oversamplers and all buffers pre-allocated in `prepareToPlay()`).
* **Zero locks, mutexes, or I/O** on the audio thread.
* **`juce::ScopedNoDenormals`** at `processBlock()` entry and **NaN/Inf sanitization** in `MasterLimiter`.
* **Zero project `/W4` warnings** on MSVC 19.51 / Ninja / JUCE 9.0.4.

## Changelog

### V2.0.0

Major milestone consolidating all V1.5.1–V1.6.3 engineering work:

* **JUCE 9.0.4 & MITOSIS Pipeline:** Migrated to JUCE 9.0.4 with single-source `VERSION`, `build.ps1` auto-rollback staging, `Tools/static_scan.py`, and full verification tracking (`VERIFICATION.md`).
* **All 8 GitHub Issue #4 Fixes:** Removed latched `SmoothedValue` members and unused `getMagnitudeForFrequency()`, fixed Model 26 inert Res, Model 10 FDN output mix, Model 24 Hilbert 2nd-order quadrature (`> 40 dB` rejection), dynamic FDN buffer sizing, audio-thread `resize()` guards, and aligned per-filter OS latency with integer-latency mode.
* **MasterLimiter:** Added Hybrid ADAA1 Clipper + True-Peak (4× ISP) + 0/2 ms Lookahead Stereo Limiter with Auto Release, Stereo Link, inline GR meter, and live PDC readout on the `CONFIG` tab.
* **Full 28-Model DSP Re-Audit:** Upgraded every single filter model (Models 0–27) for accuracy, numerical stability, musicality, and visualizer synchronization (shared `FormantTable`, `BesselTable`, `ZPlaneMaps`).
* **MOD Tab Overhaul:** Unified all 19 waveforms across LFO 1–5 (eliminating LFO5 waveform mismatch and waves 7–18 stall), added `Random/Noise/SmoothNoise/Billiard` to LFO4, fixed `1/32T` sync readout, added `bpm <= 0` safety guards, and exposed `Attack / Release` sliders for the Envelope Follower.
* **Ableton Light Default Theme:** Added WCAG-audited `Ableton Light` (`idx = 10`) as the default theme with full contrast adaptation across `PresetBrowser`, `PopupMenu`, `ToggleButton`, `TextEditor`, sliders, knobs, XY pad, and visualizer.
* **Dead-Code Cleanup:** Removed unused `TptFilterState` fields (`comb_ap_state`, `ap_out_prev`, `kilo_h`, `pa_out_prev`, `zplaneCoeffs[].h` writes), retired `FilterA_SVF_SIMD.{h,cpp}`, unreachable branches, and all project `/W4` warnings (`C4189`, `C4100`, `C4244`).
* **Visualizer Fixes:** Fixed `CONFIG` oversampling combo height and C¹-continuous `log1p` dB axis above `0 dB` across all 28 models.

### V1.1.0

* GUI overhaul (`FILTER / MOD / CONFIG` tabs, embedded Inter & JetBrains Mono fonts, 200 factory presets, resizable window, Solo buttons, LFO modulation bands), zero-alloc audio-thread refactoring, pre-built oversamplers, and `xyDepth` connection.

### V1.0.0

* Initial release — 28 filter models, XY morphing engine, 5 LFOs, envelope follower.

## Installation & Build

### VST3 / Standalone

1. Download the latest release or run `.\build.ps1`.
2. Copy `Quad-Morph Filter.vst3` to `C:\Program Files\Common Files\VST3\`.
3. Rescan plugins in your DAW (or launch `Quad-Morph Filter.exe` directly).

### Build Requirements

* **JUCE** 9.0.4 at `C:/JUCE` (or `-DJUCE_DIR=<path>`)
* **CMake** 3.24+ & **Ninja**
* **Visual Studio** 2022 / 2026 (MSVC, C++20, AVX2)
* Command: `.\build.ps1 -NoBump -SkipCopy -BuildTests`

## System Requirements

* **OS:** Windows 10 / Windows 11 (64-bit)
* **Format:** VST3 / Standalone
* **CPU:** AVX2 support required
* **RAM:** 256 MB minimum
* **Disk:** 50 MB

## 📚 User Manuals

[ ![Manual Markdown (JP)](https://img.shields.io/badge/Manual-Markdown_(JP)-blue?style=for-the-badge&logo=markdown) ](Source/Assets/QuadMorphFilter_UserManual_JP.md)
[ ![Manual Markdown (EN)](https://img.shields.io/badge/Manual-Markdown_(EN)-blue?style=for-the-badge&logo=markdown) ](Source/Assets/QuadMorphFilter_UserManual_EN.md)

## ⚠️ Disclaimer

This software is provided "as-is", without any warranty of any kind. This plugin can generate loud audio output; the user bears sole responsibility for safe monitoring levels, hearing protection, and equipment safety.

## License

This project is licensed under the GNU Affero General Public License v3.0 (**AGPLv3**) — see [LICENSE](LICENSE). Built with **JUCE 9.0.4**.

## Credits & Support

* **Developer:** @OTODESK ([X / Twitter](https://x.com/kijyoumusic))
* [![Website](https://img.shields.io/badge/Official%20Website-OTODESK-blue?style=for-the-badge)](https://otodesk4193.github.io/OTODESK_SITE/)
* **DSP References:** Zavalishin (*The Art of VA Filter Design*), Vicanek (*Matched Second Order Digital Filters*, 2016), Välimäki & Liski (2017), Parker et al. (2019), Schlecht & Habets (2017), Niemitalo (Hilbert allpass pairs).

---

**Happy Morphing! 🎵**
