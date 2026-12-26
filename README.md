# Quad Morph Filter

![Release](https://img.shields.io/badge/release-v1.5.3-blue)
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

##
<img src="Source/Assets/Main_Filter.jpg" width="820">

<sub>FILTER tab — the four-filter matrix, the combined response curve and the XY morph pad.</sub>

## Overview

**Quad Morph Filter** is a high-performance, open-source VST3 plugin featuring **28 meticulously modeled filter algorithms** that can be morphed together in real-time using an intuitive XY pad interface. Designed for advanced sound design, electronic music production, and experimental audio processing, Quad Morph Filter delivers professional-grade DSP with research-backed filter implementations ranging from iconic analog classics (Moog Ladder, TB-303) to cutting-edge digital algorithms (Z-Plane morphing, Bode frequency shifter).

Morph up to **4 different filters simultaneously** with equal-power blending, control them via 19 LFO waveforms, record your own XY patterns, and explore infinite sonic territories — all in real time with extreme audio stability.

## 🎬 Demo Videos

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

### 🎛️ 28 Premium Filter Models

A comprehensive, handcrafted collection spanning 6 distinct filter architecture categories:

* **Ladder Filters (5 models):** Iconic analog emulations including **Moog Ladder**, **TB-303 Diode** (with Accent control), **Prophet CEM3320**, **Oberheim SSM 2040**, and **Roland Jupiter**.
* **SVF Precision (9 models):** High-precision State Variable Filters including **Clean SVF**, **SEM**, **Formant (Vowel)**, **Bitcrush/SRR**, **Comb Filter**, **MS-20 Screaming**, **Phaser**, **Wavefolder**, and **CS-80**.
* **Analog Emulation (4 models):** Sophisticated analog circuit simulators: **Vactrol LPG**, **Modal Resonator**, **Nyquist Anti-alias**, and **FDN Reverb** (4-delay feedback network).
* **Digital Precision (4 models):** Mathematically perfect digital filters: **Butterworth** (flat passband), **Chebyshev** (ripple), **Bessel** (linear phase), and **Elliptic** (notch stopband).
* **Spectral (5 models):** Advanced frequency-domain processing: **Kilo All-Pass** (16 stages), **Bode Frequency Shifter** (Hilbert transform), **Z-Plane 2D Morph**, **Phased Array**, and **Phaser 2**.
* **Experimental (1 model):** **All-Pass Phaser** for texture and ambient effects.

### 🌊 Real-Time XY Morphing Engine

* **4-Filter Simultaneous Blending:** Morph between up to 4 different filter models at once with seamless, zero-artifact equal-power crossfading.
* **4 Morph Blend Algorithms:** Choose your blending curve — **Equal Power** (classic constant-energy), **Linear** (bilinear crossfade), **Smoothstep** (S-curve bias), or **Radial** (inverse-distance weighting).
* **Live Frequency Response Visualizer:** Watch the composite filter curve update in real time as you morph. Disabled filters fade to silence (no -100dB artifacts).
* **Cutoff/Resonance Direct Control:** Switch modes to control Cutoff and Resonance directly via XY position rather than morphing filters.

### 🎚️ Advanced LFO System

**19 Waveforms:**
- Classic: Sine, Sawtooth, Pulse, Triangle
- Random: Random 1/2, White Noise, Smooth Noise
- Geometric: Spirograph, Torus Knot, Lissajous, Spiral, Star, Rose, Lemniscate
- Dynamic: Billiard (collision bouncing), Polygon, Lorenz/Henon Attractor
- Special: Recording (hand-drawn XY patterns)

**3 Independent LFO Systems + Modulation Engines:**
- **LFO1:** Morphing parameter modulation (XY position)
- **LFO2:** Cutoff frequency modulation
- **LFO3:** Resonance modulation
- **LFO4:** Rate Modulation (modulate LFO1/2/3 frequencies)
- **LFO5:** Dry/Wet Range Modulation (control mix amount via LFO)

**Precise Timing Control:**
* Tempo sync: 8/1 → 1/64 with Dot (1.5×) and Triplet (2/3×) variants
* Freeform rate: 0.01 – 20.0 Hz
* Per-LFO phase, fade-in time, and per-band spread controls

**Recording & Playback:**
* Draw custom XY patterns directly on the morph pad via mouse
* Tab-based LFO selection (LFO1/2/3) prevents recording confusion
* Real-time grid visualization during capture
* Lock-free atomic operations ensure audio thread safety

### 🔊 Professional Audio Features

* **Oversampling (4 modes):** Off / Auto / 2× / 4× — crucial for Moog and TB-303 models to suppress aliasing under high resonance.
* **Envelope Follower:** Sidechain-style input tracking with Depth and Invert controls.
* **Dry/Wet Mix:** Smooth linear interpolation of wet/dry blend (τ = 50 ms) eliminates zipper noise under automation.
* **Master Output Gain:** Professional-grade gain staging (-36 to +24 dB).
* **Limiter Ceiling:** Transparent RMS-tracking limiter with adjustable ceiling threshold.
* **Automatic Gain Compensation (AGC):** Moog and TB-303 models dynamically scale output to maintain perceived loudness under resonance boost.

### 🎨 Pro UI & Visualization  *(rebuilt in V1.1.0)*

* **Tabbed Layout — FILTER / MOD / OUT:** Everything used to be crammed into one screen. Controls are now grouped by purpose, which frees a large amount of vertical space for the response curve.
* **Large Filter Response Display:** Each of A/B/C/D is drawn as its own translucent curve (opacity follows the current morph weight), with the composite response on top as a glowing main line over a gradient fill. Cutoff positions are marked per filter.
* **Compressed dB Axis:** Above 0 dB the axis is square-root compressed, so +70 dB resonance peaks no longer flatten against the ceiling while the passband stays readable.
* **10 Color Themes:** Midnight / Sakura / Ocean / Forest / Sunset / Mono / Neon / Vaporwave / Amber / Arctic, switchable from the header and saved with the preset.
* **Resizable Window:** Drag the bottom-right corner. The whole UI is scaled by an affine transform at a fixed aspect ratio, so nothing reflows or breaks (70 % – 160 %).
* **Inline Bar Sliders:** Parameter name and value are drawn inside the bar itself. No separate labels or text boxes, so each control gets far more usable width — and the value units (Hz / dB / % / ° / s) are formatted per parameter.
* **LFO→Cut / LFO→Res Assignment Inline:** The per-filter modulation routing now lives on the filter's own row instead of a separate matrix.
* **LFO Tab Navigation:** Visual tabs to select which LFO is being edited or recorded — prevents accidental overwrites.
* **Parameter Smoothing:** All slider changes are interpolated to eliminate clicks and pops.

> **Removed in V1.1.0:** the *E-Button* background randomizer. Its role is taken over by the proper 10-theme selector, now on the CONFIG tab.

##
<img src="Source/Assets/Mod.jpg" width="820">

<sub>MOD tab — LFO 1-3 with their waveform, sync, range, phase, fade and filter-spread controls, plus LFO4 (rate modulation), LFO5 (dry/wet) and the envelope follower.</sub>


## Presets

<img src="Source/Assets/PRESET.jpg" width="820">

<sub>The preset browser, opened from the PRESET button in the header.</sub>

**200 factory presets** are built in, organised into ten categories:

| Category | What it covers |
|---|---|
| Classic Analog | Moog, CEM3320, SSM2040, Jupiter, SEM and CS-80 staples |
| Acid & Squelch | TB-303 territory — high resonance with tempo-synced movement |
| Vocal & Formant | The Vowel filter morphing between vowel positions |
| Rhythmic & Gated | Synced LFOs used as gates and choppers |
| Ambient & Space | FDN reverb, waveguide and modal resonators |
| Metallic & Resonant | Comb, modal and waveguide ringing |
| Lo-Fi & Digital | Bitcrush and Nyquist AA textures |
| Motion & Morph | Filter spread and 2-D waveforms rotating the four filters |
| FX & Special | Phaser, Bode shifter, wavefolder, phased array |
| Bass & Sub | Low-register patches with restrained resonance |

The browser has four views — **All / Factory / User / Favorites** — with a subcategory column and a search box. A single click loads; clicking the star keeps a preset in Favorites. Favourites are shared between plugin instances, and the file is re-read and merged on every write so two open windows never overwrite each other's list.

**Random** inside the browser loads a random preset *from whatever the list is currently showing*, so you can shuffle within a single category or within your favourites.

### Header controls

| Button | What it does |
|---|---|
| ◀ ▶ | Step through the factory presets one at a time, wrapping at either end |
| PRESET | Open and close the browser |
| RANDOM | Generate a **new** patch (see below) — not the same as the browser's Random |
| RESET | Return every parameter to its default, after a confirmation dialog |

### About RANDOM

Scattering uniform random numbers across every parameter almost always produces something unusable, so the generator works under four constraints. It picks **one voicing character** (Analog, Aggressive, Resonant, Clean, Digital or Spatial) and draws all four models from that group rather than independently. It **spreads the four cutoffs** along a logarithmic curve so they divide the spectrum instead of fighting over one band. It **scales resonance down as more filters are active**, and further for the higher bands. LFOs are **tempo-synced** and limited to 8 bars through 1 beat. Output gain, dry/wet and the ceiling are never randomised, so there are no level accidents.

### Saving your own

Type a name, optionally a subcategory, and press Save. Presets are stored as XML under `Documents/OTODESK/QuadMorphFilter/Presets`, with the subcategory becoming a folder. Right-click a user preset to delete it.


## Filter Models Guide

### Complete Model Reference

Quad Morph Filter ships with **28 handcrafted filter models**, each optimized for specific sonic characteristics. Select any combination of 4 filters to morph between:

| Model # | Name | Category | Type | Slope | Description |
|---|---|---|---|---|---|
| 0 | Clean SVF | SVF | LP/BP/HP/Notch | 12/24/48/96 dB/oct | Pristine state-variable filter, zero aliasing |
| 1 | Moog Ladder | Ladder | LP only | 24 dB/oct | Classic 4-pole tanh nonlinearity, Newton-Raphson iteration, ADAA |
| 2 | TB-303 Diode | Ladder | LP only | 24 dB/oct | Iconic acid synth filter with Accent Off/Low/High control |
| 3 | SEM (Oberheim) | SVF | LP/BP/HP/Notch | 24 dB/oct | Oberheim classic with soft clipping saturation |
| 4 | Bitcrush/SRR | SVF | LP/BP/HP/Notch | 24 dB/oct | Sample-rate reduction effect, ultra-lo-fi textures |
| 5 | Formant (Vowel) | SVF | LP/BP/HP/Notch | 24 dB/oct | 3-parallel SVF array for vowel morphing |
| 6 | Comb Filter | SVF | LP/BP/HP/Notch | 24 dB/oct | Delay-line comb with variable feedback |
| 7 | MS-20 Screaming | SVF | LP/BP/HP/Notch | 24 dB/oct | Korg MS-20 recreation with extreme resonance |
| 8 | All-Pass Phaser | Spectral | LP/BP/HP/Notch | 24 dB/oct | 16-stage all-pass network, subtle phasing |
| 9 | Wavefolder | SVF | LP/BP/HP/Notch | 24 dB/oct | Sine expansion with ADAA anti-aliasing |
| 10 | FDN Reverb | Experimental | LP/BP/HP/Notch | 24 dB/oct | 4-delay feedback network (Room/Hall/Cave/Plate) |
| 11 | Kilo All-Pass | Spectral | LP/BP/HP/Notch | 24 dB/oct | 16-stage all-pass cascade, dense modulation |
| 12 | CEM3320 (Prophet) | Ladder | LP only | 24 dB/oct | Curtis CEM3320 emulation with soft nonlinearity |
| 13 | SSM 2040 (OB) | Ladder | LP only | 24 dB/oct | Oberheim classic with asymmetric soft clipping |
| 14 | CS-80 (Yamaha) | SVF | LP/BP/HP/Notch | 24 dB/oct | Legendary polyphonic synth filter |
| 15 | Jupiter (Roland) | Ladder | LP only | 24 dB/oct | Roland SH-101 / Jupiter-8 diode ladder |
| 16 | EDP Wasp (CMOS) | SVF | LP/BP/HP/Notch | 24 dB/oct | CMOS inverter-based nonlinear SVF with asymmetric clipping |
| 17 | Butterworth | DigitalPrecision | LP/BP/HP/Notch | 12/24/48/96 dB/oct | Maximally flat passband response |
| 18 | Chebyshev | DigitalPrecision | LP/BP/HP/Notch | 12/24/48/96 dB/oct | Controlled passband ripple, sharp transition |
| 19 | Bessel | DigitalPrecision | LP/BP/HP/Notch | 12/24/48/96 dB/oct | Linear phase response, minimal ringing |
| 20 | Elliptic | DigitalPrecision | LP/BP/HP/Notch | 12/24/48/96 dB/oct | Equiripple passband/stopband, sharp edge |
| 21 | Vactrol LPG | AnalogEmulation | LP only | 12 dB/oct | LED-driven optical low-pass gate, vintage warmth |
| 22 | Modal Resonator | AnalogEmulation | LP/BP/HP/Notch | 24 dB/oct | 8 formant bands, speech-like textures |
| 23 | Waveguide Mesh | SVF | LP/BP/HP/Notch | 24 dB/oct | String synthesis mesh, metallic rings |
| 24 | Bode Frequency Shifter | Spectral | LP/BP/HP/Notch | N/A | Hilbert-transform-based frequency shift (±5 kHz) |
| 25 | Z-Plane 2D Morph | Spectral | LP/BP/HP/Notch | 24 dB/oct | 7-biquad pole-placement morphing |
| 26 | Phased Array 2 | Spectral | LP/BP/HP/Notch | 24 dB/oct | Advanced all-pass stereo decorrelation |
| 27 | Nyquist Anti-alias | AnalogEmulation | LP/HP | 12 dB/oct | Transparent high-frequency limiter |

### Cutoff Algorithms

**Cutoff Algo** maps the morph XY position onto a cutoff frequency and a resonance value, and **XY Depth** decides how much of that mapping reaches the filters. At the default depth of 0 % the Cut / Res sliders are used unchanged and the algorithm has no audible effect; raise the depth and moving the XY pad sweeps every filter as well as morphing between them.

| Mode | Range | Description |
|---|---|---|
| **Absolute (Abs)** | 20 Hz – 20 kHz | Direct frequency position (20 Hz at left, 20 kHz at right) |
| **Relative (Rel)** | ±4 octaves | Centred on 632 Hz; X deviation gives ±4 octaves, Y gives ±2 octaves of resonance |
| **Zone (Zone)** | Asymmetric | Different scaling for the left/right and upper/lower regions (musical control) |

The blend is geometric (a linear interpolation in the logarithmic domain), so the perceived movement is even across the whole depth range.

> **Note for V1.0.0 users:** in V1.0.0 the Cutoff Algo selector was present in the UI but never reached the DSP, so it did not change the sound. V1.1.0 connects it through the new XY Depth control, which defaults to 0 % — existing projects therefore sound exactly as before until you raise it.


## LFO System Guide

### 19 LFO Waveforms

| # | Name | Category | Description |
|---|---|---|---|
| 1 | Sine | Classic | Pure sinusoid, smooth modulation |
| 2 | Sawtooth | Classic | Ramp up, bright metallic sweep |
| 3 | Pulse | Classic | Pulse wave, adjustable duty cycle |
| 4 | Triangle | Classic | Linear ramp, intermediate brightness |
| 5 | Random 1 | Random | Step-wise random jumps |
| 6 | Random 2 | Random | Smooth random interpolation |
| 7 | Noise | Random | White noise continuous modulation |
| 8 | Smooth Noise | Random | Hermite-interpolated noise, organic feel |
| 9 | Spirograph | Geometric | Epitrochoid pattern, spiral curves |
| 10 | Torus Knot | Geometric | 3D knot unwrap, complex topology |
| 11 | Lissajous | Geometric | 3:2 frequency ratio parametric curve |
| 12 | Spiral | Geometric | Logarithmic spiral, organic growth |
| 13 | Star | Geometric | Radial star pattern, rhythmic pulses |
| 14 | Rose | Geometric | Polar rose curve (Rhodonea), petals |
| 15 | Lemniscate | Geometric | Figure-8 infinity loop pattern |
| 16 | Billiard | Dynamic | Ball bouncing in a box, collision physics |
| 17 | Polygon | Dynamic | Step waveform with N-sided geometry |
| 18 | Attractor | Dynamic | Lorenz/Henon chaotic attractor, unpredictable |
| 19 | Recording | Special | Hand-drawn XY patterns from morph pad |

### LFO Controls (per LFO)

| Parameter | Range | Default | Description |
|---|---|---|---|
| Enable | On/Off | Off | Activate LFO modulation |
| Wave | 1–19 | Sine | Waveform selection |
| Step Mode | On/Off | Off | Quantize to steps instead of smooth sweep |
| Sync | On/Off | On | Lock to DAW tempo (vs. freeform) |
| Rate (Sync) | 8/1 – 1/64 | 1/4 | Tempo-synchronized note divisions |
| Rate (Free) | 0.01 – 20.0 Hz | 1.0 Hz | Freeform frequency (Hz) |
| Min | 0.0 – 1.0 | 0.0 | Lower modulation bound |
| Max | 0.0 – 1.0 | 1.0 | Upper modulation bound |
| Phase | 0° – 360° | 0° | LFO phase offset |
| Fade In | 0 – 10 s | 0 s | Fade-in time on plugin load |
| Spread | 0° – 360° | 0° | Per-filter phase offset (Spread) |

### LFO4: Rate Modulation

Modulate the playback rate of LFO1, LFO2, and LFO3 independently:

| Parameter | Range | Default | Description |
|---|---|---|---|
| Enable | On/Off | Off | Activate LFO4 |
| Wave | 1–19 | Sine | LFO4 waveform |
| Depth | 0 – 4.0 | 0 | Rate modulation amount (multiplication factor) |
| Assign to LFO1/2/3 | On/Off | Only LFO1 | Which LFO(s) to modulate |

### LFO5: Dry/Wet Range Modulation

Control the minimum and maximum mix level of the wet signal via LFO5:

| Parameter | Range | Default | Description |
|---|---|---|---|
| Enable | On/Off | Off | Activate LFO5 |
| Wave | 1–19 | Sine | LFO5 waveform |
| Min | 0 – 100% | 0% | Minimum wet level during LFO cycle |
| Max | 0 – 100% | 100% | Maximum wet level during LFO cycle |


## Parameter Reference

### Filter Parameters (per Filter A/B/C/D)

| Parameter | Range | Default | Description |
|---|---|---|---|
| Enable | On/Off | A: On / B,C,D: Off | Activate filter in morph blend |
| Model | 0 – 27 | A: 0 / B: 1 / C: 3 / D: 14 | Filter model selection |
| Type | LP / BP / HP / Notch | LP | Filter type |
| Slope | 12/24/48/96 dB/oct | 24 dB/oct | Filter steepness (not all models support all slopes) |
| Cutoff | 20 Hz – 20 kHz | 1000 Hz | Cutoff frequency (log scale) |
| Res / Ctrl | 0.1 – 10.0 | 0.707 | Resonance / Emphasis / Feedback |

### Morph & Blend

| Parameter | Range | Default | Description |
|---|---|---|---|
| Base X | 0.0 – 1.0 | 0.5 | XY pad X position (left = 0, right = 1) |
| Base Y | 0.0 – 1.0 | 0.5 | XY pad Y position (top = 0, bottom = 1) |
| Morph Blend | EqPwr / Linear / Smooth / Radial | EqPwr | Blending algorithm for 4-filter combination |
| Cutoff Algo | Abs / Rel / Zone | Abs | Mapping from XY position to cutoff / resonance |
| XY Depth | 0 – 100% | 0% | How much the Cutoff Algo mapping drives every filter's cutoff and resonance |

### LFO Cut/Res Modulation (per Filter)

| Parameter | Range | Default | Description |
|---|---|---|---|
| LFO Cut Src | Off / +X / +Y / -X / -Y | Off | Cutoff modulation source from LFO2 |
| LFO Res Src | Off / +X / +Y / -X / -Y | Off | Resonance modulation source from LFO3 |

### Master Controls

| Parameter | Range | Default | Description |
|---|---|---|---|
| Output Gain | -36 – +24 dB | 0 dB | Master output level |
| Dry/Wet | 0 – 100% | 100% | Wet signal blend ratio |
| Limit Ceil | -36 – 0 dB | -0.1 dB | Output limiter ceiling threshold |
| OS Quality | Off / Auto / 2× / 4× | Auto | Oversampling mode (2× for Moog/TB-303) |

### Global Settings

| Parameter | Range | Default | Description |
|---|---|---|---|
| Envelope Follower Enable | On/Off | Off | Activate input envelope tracking |
| Envelope Depth | 0 – 100% | 50% | Envelope follower modulation amount |
| Envelope Invert | On/Off | Off | Invert envelope polarity |
| GUI Theme | 10 themes | Midnight | Color theme (display only, not automatable) |

Envelope Depth, GUI Theme and Oversampling all live on the **CONFIG** tab.

<img src="Source/Assets/Config.jpg" width="820">

<sub>CONFIG tab — morph settings, colour theme, oversampling quality and plugin information.</sub>


## Changelog

### V1.1.0

**GUI overhaul plus a round of DSP fixes.** All V1.0.0 parameter IDs are preserved and one parameter is added (`xyDepth`, default 0 %), so existing projects and presets load correctly. Most of the DSP work below is either inaudible at 44.1/48 kHz or gated behind a control that defaults to off, but **Models 12 and 13 do sound different** — see the DSP section.

#### Audio-affecting changes

* **Model 12 (CEM3320)** — renamed from "Prophet (Curtis)", input gain raised 1.1 → 1.4, and BP / HP response types enabled.
* **Model 13 (SSM2040)** — added asymmetric soft-clipping (`ssm2040Sat`) for a more authentic saturation character.
* **Cutoff Algo is now connected to the DSP.** In V1.0.0 the selector existed in the UI but its result was discarded, so it had no effect on the sound. It now drives every filter's cutoff and resonance through the new **XY Depth** control. XY Depth defaults to 0 %, which reproduces the V1.0.0 sound exactly.
* **LFO1 (Morph) Rand1 and Filter Spread now reach the morph weights.** These modes produce four independent per-filter values, but only two of them were being read (as a 2-D position); the remaining two were discarded. All four are now used directly as the filter weights, matching how LFO2 and LFO3 already behaved. Rand1 makes the four filters fade in and out independently; Spread makes them rise in sequence.

#### DSP correctness fixes (inaudible at common sample rates)

* **AGC and the MS-20 DC blocker are now sample-rate independent.** Their time constants were hard-coded for 44.1 kHz, so at 96/192 kHz the AGC responded several times too fast and the MS-20 DC blocker's corner rose from 3.5 Hz to roughly 15 Hz, thinning the low end. Both are now derived from the effective rate — including the oversampled rate, since these run inside the oversampled loop.
* **FDN Reverb (Model 10) delay buffers enlarged 16384 → 65536 samples.** The Cave and Hall presets need up to ~44,000 samples at 192 kHz and were silently clamped, collapsing the reverb tail at high sample rates.
* **LFO4 rate calculation fixed** in sync mode (the sync time was used directly instead of its reciprocal, and the phase increment was missing its 2π factor).
* Comb / Waveguide delay indices now use a named constant with a range clamp instead of a hard-coded mask.
* `spreadActive` is now cleared when an LFO is disabled; previously it stayed set and frozen modulation values kept being applied.

#### Host compatibility

* **Only mono and stereo layouts are accepted now.** `isBusesLayoutSupported` previously returned `true` for every layout, while the processing code assumed at most two channels and used fixed size-2 arrays. A host instantiating the plugin with three or more channels could overrun those buffers. The channel count is also clamped defensively inside `processBlock`.
* **Latency changes are reported to the host.** Switching OS Quality — or changing a filter model while OS Quality is on Auto — alters the oversampling latency, but `setLatencySamples` was only ever called from `prepareToPlay`, leaving the host's delay compensation stale. The current latency is now published whenever it changes.

#### Performance and real-time safety

* **Oversamplers are no longer rebuilt on the audio thread.** Changing a filter model with OS Quality on Auto (the default) ran `std::make_unique`, `initProcessing` and a deallocation of the previous instance from inside `processBlock` — allocation and freeing on the real-time thread during the most common user action. Both the 2× and 4× oversamplers are now built up front in `prepareToPlay`, and switching is a pointer selection.
* **Removed all heap allocation from the audio thread.** Parameter IDs were being assembled with `juce::String` concatenation inside `processBlock` and the LFO engines (`"cutoff" + s`, `"lfo" + String(i+1)` and so on), causing roughly 78 allocations per block — about 10,000 malloc calls per second on the real-time thread. All parameter pointers are now resolved once in the constructor.
* Removed ~70 string-keyed parameter lookups per block, including four per *sample* in the mix loop.
* Loop invariants hoisted out of the sample loop; the morph weight calculation is now skipped entirely when it cannot change within a block.
* Removed a dead `FilterA_SVF_SIMD` instance that cleared four buffers every block for no reason, an unused 128 KB waveguide buffer per filter instance, and a ~45-line block-rate weight calculation whose result was never read.

#### Presets and workflow

* **200 factory presets** across ten categories, with a three-column browser (category / subcategory / list), a search box and favourites. Favourites are shared across instances and merged on write, so two open windows never clobber each other's list.
* **User presets** save to `Documents/OTODESK/QuadMorphFilter/Presets` as XML; the optional subcategory becomes a folder. Right-click to delete.
* **◀ ▶ in the header** step through the factory presets, and the current preset name is shown between them.
* **RANDOM** generates a new patch under musical constraints rather than scattering uniform noise across the parameters — one voicing character, cutoffs spread across the spectrum, resonance scaled to the number of active filters, and tempo-synced LFOs. Output levels are never randomised.
* **RESET** returns everything to defaults behind a confirmation dialog.
* The preset name, the factory index and the window size are stored in the plugin state, so they survive both a DAW reload and simply closing and reopening the editor.

#### GUI

* **Tabs are now FILTER / MOD / CONFIG.** The output stage moved onto the FILTER tab as three knobs, and the morph settings, colour theme and oversampling moved to CONFIG.
* **Embedded fonts.** Inter for the interface and JetBrains Mono for numeric readouts, both bundled under SIL OFL 1.1 (licence text included in `Source/Assets/Fonts/`). Values are monospaced so the digits stop shifting as modulated numbers change.
* **Solo buttons.** Each filter row has an `S` next to its on/off button. Solo is exclusive, overrides the enable switch the way a mixer does, and applies to both the audio and the response display — the soloed curve is filled with a gradient in that filter's own colour. Solo is deliberately not stored in the plugin state, so it always releases when a project is reopened.
* **LFO modulation is shown on the sliders.** When LFO2 or LFO3 is assigned to a filter's cutoff or resonance, the slider draws a translucent band from the knob position to the modulated position with a bright moving tip, and the numeric readout follows the value actually reaching the filter.
* **Model descriptions.** Hovering a MODEL selector shows a one-line explanation below the MORPH section, including what the Res knob does on models where it is not a conventional resonance control.
* Cutoff and Resonance sliders shortened to three quarters of their previous length to make room for the Solo column; the LFO columns are now right-aligned so they stay put at any window size.
* Tabbed layout (FILTER / MOD / OUT) replaces the single crowded page.
* Filter response display enlarged and redrawn: per-filter translucent curves weighted by morph amount, composite curve with glow and gradient fill, per-filter cutoff markers, refined grid.
* dB axis is now compressed above 0 dB so high-resonance peaks stay on screen.
* 10 selectable color themes, stored in the plugin state (`colorTheme`).
* Window is resizable at a fixed aspect ratio (70 % – 160 %).
* Sliders redesigned: name and value are rendered inside the bar with per-parameter units.
* Per-filter LFO→Cut / LFO→Res assignment moved onto each filter row.
* `LookAndFeel::setDefaultLookAndFeel` replaced with a per-editor `setLookAndFeel`, so multiple instances no longer overwrite each other's appearance.
* Frequency-response computation now reads parameters once per frame instead of once per pixel per filter (large drop in UI CPU usage).
* Removed the E-Button background randomizer (superseded by the theme selector).

### V1.0.0

* Initial release — 28 filter models, XY morphing engine, 5 LFOs, envelope follower.


## Installation

### VST3 Plugin Installation

1. Download the latest `QuadMorphFilter.vst3` from the [Releases](https://github.com/OTODESK4193/QuadMorphFilter/releases/latest) page.
2. Copy the `.vst3` folder to your VST3 plugin directory:
   ```
   C:\Program Files\Common Files\VST3\
   ```
3. Rescan your plugins in Ableton Live (or your DAW of choice).

### Standalone Application

A standalone executable is also provided — no DAW installation required. Simply run `Quad-Morph Filter.exe` directly.

## 📚 User Guide

Comprehensive user manuals covering detailed operation, advanced techniques, and DSP background are included with this repository.

[ ![Manual Markdown (JP)](https://img.shields.io/badge/Manual-Markdown_(JP)-blue?style=for-the-badge&logo=markdown) ](Source/Assets/QuadMorphFilter_UserManual_JP.md)

[ ![Manual Markdown (EN)](https://img.shields.io/badge/Manual-Markdown_(EN)-blue?style=for-the-badge&logo=markdown) ](Source/Assets/QuadMorphFilter_UserManual_EN.md)

### Build Requirements

* **JUCE** 9.0.4 — place at `C:/JUCE` or pass `-DJUCE_DIR=<path>`
* **CMake** 3.24 or higher + **Ninja** (used by `build.ps1`)
* **Visual Studio** 2022 / 2026 (MSVC, C++20)
* **AVX2-capable CPU** (`/arch:AVX2` / `-mavx2 -mfma` compile flags)
* Build & verify: `.\build.ps1 -NoBump -SkipCopy -BuildTests` (stages outputs to `dist\latest\`)


## System Requirements

* **OS:** Windows 10 / Windows 11 (64-bit)
* **Format:** VST3 / Standalone
* **CPU:** AVX2 support required
* **RAM:** 256 MB minimum
* **Disk:** 50 MB for plugin + sample assets

> ⚠️ **Compatibility Notice:** This plugin is compiled and optimized exclusively for Windows 64-bit with AVX2. Verified operation is confirmed in **Ableton Live 11 / 12**. Other DAWs (FL Studio, Bitwig, Studio One, Cubase, Reaper, Logic Pro, etc.) may work but are currently unverified. Use at your own risk outside of Ableton Live.


## Technical Architecture

### Signal Flow Diagram

```
Stereo Input (L/R)
    │
    ├─► [Dry Buffer Cache]
    │
    ├─► [LFO Engine Processing] ────────────────────┐
    │   ├── LFO1 (Morph modulation)                  │
    │   ├── LFO2 (Cutoff modulation)                 │
    │   ├── LFO3 (Resonance modulation)              │
    │   ├── LFO4 (Rate modulation)                   │
    │   └── LFO5 (Dry/Wet modulation)                │
    │                                                 │
    ├─► [XY Position Calculation]                    │
    │   ├── Morph Blend Mode: 4-filter blend        │
    │   └── Cutoff Mode: Direct Cutoff/Reso         │
    │                                                 │
    ├─► [Enabled Filter Detection]                  │
    │   └── Count enabled filters (A/B/C/D)         │
    │                                                 │
    ├─► [Weight Mix Calculation] ◄───────────────────┘
    │   ├── if enabledCount ≤ 1: constant weights   │
    │   └── if enabledCount > 1: morphBlend algo    │
    │                                                 │
    ├─► [Per-Sample Filter Update]                  │
    │   ├── TptFilter A: Model selection            │
    │   ├── TptFilter B: Cutoff/Reso modulation     │
    │   ├── TptFilter C: Envelope Follower (opt)    │
    │   └── TptFilter D: Oversampling (2×/4×)       │
    │                                                 │
    ├─► [Parallel Filter Processing]                │
    │   ├── Filter A (TptFilter dispatcher)          │
    │   ├── Filter B (TptFilter dispatcher)          │
    │   ├── Filter C (TptFilter dispatcher)          │
    │   └── Filter D (TptFilter dispatcher)          │
    │                                                 │
    ├─► [4-Filter Weighted Sum]                     │
    │   └── Output = wA×A + wB×B + wC×C + wD×D     │
    │                                                 │
    ├─► [Dry/Wet Smooth Crossfade]                  │
    │   └── Linear interpolation (τ = 50 ms)        │
    │                                                 │
    ├─► [Master Gain + Limiter]                     │
    │   ├── Output gain (dB)                         │
    │   └── RMS-tracking brick-wall limiter         │
    │                                                 │
    └─► Stereo Output (L/R)
```

### Core DSP Components

| Component | Purpose |
|---|---|
| **LfoEngine** | 19 waveform generation, tempo sync, recording playback |
| **TptFilter** | 28-model dispatcher with per-model coefficient management |
| **FilterA_SVF_SIMD** | *Retired* (not linked in CMake; kept in tree as reference only; no SIMD intrinsics) |
| **MorphEngine** | 4-way equal-power blend algorithms |
| **FilterVisualizer** | Real-time 1024-point frequency response display |
| **XYPadComponent** | Morph control, LFO tab navigation, Recording grid |

### Real-Time Safety

Quad Morph Filter adheres to the strictest real-time audio constraints:

* **Zero Heap Allocation on Audio Thread:** All buffers pre-allocated in `prepareToPlay()`. No dynamic memory operations in `processBlock()`.
* **Lock-Free Parameter Dispatch:** Smart parameter caching prevents unnecessary DSP recalculation.
* **ScopedNoDenormals:** Applied at `processBlock` entry to suppress denormal CPU spikes.
* **SmoothedValue Automation:** Gain changes interpolated sample-by-sample to eliminate zipper noise.
* **Safe Timer Management:** `stopTimer()` explicitly called in UI component destructors to prevent DAW cleanup-order crashes.


## ⚠️ Disclaimer

### Software Warranty

This software is provided "as-is", without any warranty of any kind. While extreme care has been taken to ensure real-time safety, audio stability, and Ableton Live compatibility through rigorous testing and professional DSP practices, unexpected behavior may still occur in edge cases or unsupported hosts. Use at your own risk in mission-critical production environments.

### 🔊 Audio Output & Hearing Protection — Critical Notice

**This plugin can generate loud audio output. User bears sole responsibility for safe audio monitoring.**

* **HEARING DAMAGE RISK:** Prolonged exposure to loud sound (≥85 dB SPL) can cause permanent hearing loss. This risk applies regardless of equipment type or volume settings.

* **SPEAKER / HEADPHONE USE:** Always monitor output levels carefully when using speakers or headphones. Start with low volume and gradually increase. Never wear headphones at maximum volume. Take regular breaks during extended use.

* **SELF RESPONSIBILITY:** The user assumes complete and exclusive responsibility for:
  - Setting appropriate monitoring levels
  - Protecting their own hearing and that of others
  - Equipment safety and damage risk
  - All consequences of audio output usage

* **NO LIABILITY:** The developer(s) and distributor(s) of this software assume no liability for:
  - Hearing loss, tinnitus, or any physical harm
  - Equipment damage due to audio output
  - Any injury or damage caused by improper use

* **USE AT YOUR OWN RISK:** By using this plugin, you acknowledge and accept all audio-related risks inherent to audio production software. If you are sensitive to loud sounds or have any hearing condition, consult an audio professional or medical advisor before use.

---

**Your hearing is irreplaceable. Prioritize hearing protection at all times.** 🎧


## License

This project is licensed under the GNU Affero General Public License v3.0 (AGPLv3) - see the [LICENSE](LICENSE) file for details.
This software is built using the **JUCE 8** framework. In accordance with JUCE 8's open-source licensing terms, this entire project is distributed under the AGPLv3.

## Credits

**Developer:** @OTODESK

**Music Production Background:** Electronic Music, Sound Design, DSP Engineering, JUCE plugin development

**Target DAW:** Ableton Live 11 / 12

**Framework:** JUCE 9.0.4

**DSP References:**
- Välimäki & Liski — *"Accurate Cascade Graphic Equalizer"* (2017)
- Vicanek — *"Matched Second Order Digital Filters"* (2016)
- Schattschneider & Zölzer — *"New methods for pitch shifting and time stretching"* (2014)
- Schlecht & Habets — *"On Lossless Feedback Delay Networks"* (2017)
- Parker et al. — *"Modelling plate and spring reverberation using DSP-informed DNN"* (2019)


## Support

* **Social / Demo:** [@OTODESK](https://x.com/kijyoumusic)
* [![Website](https://img.shields.io/badge/Official%20Website-OTODESK-blue?style=for-the-badge)](https://otodesk4193.github.io/OTODESK_SITE/)

---

**Happy Morphing! 🎵**
