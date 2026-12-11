# CR4PL4BS

A modular glitch / electroacoustic performance workstation for macOS — our own
take on the Gleetchlab idea (Giorgio Sancristoforo): six loopers, a pile of
strange processors, one routing matrix in the spirit of the EMS pin matrix,
no timeline. Time just flows.

Built from scratch in C++17 / JUCE 8. The DSP engine (`Source/core`,
`Source/modules`) has no JUCE dependency and is tested offline.

## What's inside

| Area | Modules |
|---|---|
| **Loopers ×6** | play / rec / overdub / one-shot, speed ±4 (reverse), stretch + pitch, crossfaded loop wraps, random loop points (drunk / random / unique, clocked internal / external / stochastic / by level), loop-point automation, 4-band EQ, bit + sample-rate crusher, lo/hi cut, crop + undo, write WAV, load **any** file as raw data |
| **Granular / buffer** | Grainy (7 sources, 1–40 grains, random zone), Fluffy Clouds, Lazy DJ automixer, Disgregator *(GL1/2)*, CD Skipper *(GL2/X)* |
| **Time / pitch** | Harmony (4 shifters + delays), Echogeek (4-head drum echo), Superlooper (60 s overdub + undo), Electronic Dysphemia (stutter), Flicker *(GL1/2)* |
| **Tone** | Muug ladder filter (random cutoff), Dirty Friend (5 tube blends, 10 noise flavours), Modal Resonator (12 modes, audio- or MIDI-played) |
| **Spectral** | Dual Spectral Delay (16 bands), Spectral Beauty (256 bands, modes A–D), Spectral Processor (16-band re-patchable vocoder) |
| **Mixing / space** | Mixer (10 ch + 4 bus, solo/mute/send), Tropical Mixer (min/max algebra), Orbit surround panner (quad / octo) |
| **Sources** | Generators (4 drifting oscillators + 10 noises, clocked AR) , 4 stereo hardware inputs (mono switch) |
| **Clocks & modulation** | BPM clock, 2 stochastic clocks, external clock from any input, 4 global mod sources (LFO / S&H / drunk) assignable to **any** knob |

## New in 0.2

* **Bars like the Looperat**: every looper has a musical LENGTH (guessed on load, 1/2 and x2), **SYNC** to the BPM (phase-aligned), a **GRID** of 1-64 parts with snapping, REC in **1/2/4/8/16 bars** (starts on the next bar, stops itself).
* **Loops you can grab**: drag the loop edges, drag the loop body to move it, mouse wheel nudges it by one grid part, Shift = free, Alt/Cmd = random zone. Bar ruler above the waveform.
* **Random everywhere**: RND on every module and every looper, RANDOM PATCH (always audible, never a feedback loop), RANDOM ALL (glides over the MORPH time). Looper random mode **Grid** jumps between grid parts.
* **DEMO**: six synthesised loops + 10 scenes on the snapshot buttons (hover for a description).
* **Matrix**: bigger, grouped (loopers / sources / effects / spectral / mix), COMPACT hides rare ports, plain-language list of active connections with level sliders, LOOPS / SPLIT / PANEL layouts.
* Bigger, clearer type (Avenir Next Condensed), a tooltip for every control, live band displays on the spectral modules.
* Self test: `CRL_SELFTEST=report.txt ./CR4PL4BS` drives the whole app (demo, snapshots, save/load, crop/undo, bar recording, MIDI learn, all randomisers, skins).

## New in 0.3

* **Logo A4**: outlined wordmark in thin brackets, subline over the full width.
* **FX dice per loop track** (FX button): 1-2 random effects with random settings between the looper and its mixer channel; only effects no other track uses, so tracks never share an effect and no feedback loop appears. Shift-click = dry. Chains are saved with the project.
* **Quick guide overlay** (? or H): numbered markers on the real controls, German explanations, optional at start.

## Better handling than the original

* **One matrix** for everything (no separate patchbay). Rows = outputs, columns = inputs. Click = on/off, drag = **level per connection**, right-click = clear row/column. Ramped connections (0 ms … 2 min).
* **Quick patch** boxes (`IN <-` / `OUT ->`) on every module panel.
* Modules **sleep automatically** when nothing is patched into them (no "activate the window" step), and wake up for their tail.
* **First take sets the loop length** and starts playing; REC on a filled looper overdubs. Loaded samples play immediately.
* **Snapshots 1–10 as visible buttons** with **morphing** (continuous parameters glide). Shift-click / Shift+number stores.
* **Every knob**: right-click → MIDI learn, modulate by Mod A–D, reset. Double-click = default.
* **Projects** save everything incl. samples; live takes / crops are written next to the project automatically.
* Recorder: one click start, one click stop, auto-named 24-bit WAV in `~/Music/CR4PL4BS/Recordings`.
* Crop is undoable (Cmd+Z), default buffer 256 samples (not 1024).

## Build

```bash
cmake -S . -B build -G Xcode          # fetches JUCE 8.0.9 automatically
cmake --build build --config Release --target Cr4pl4bs
```

Or let GitHub Actions do it: every push builds a universal (Apple Silicon + Intel) app
on `macos-15`; download it from the run's *Artifacts*. The build is ad-hoc signed, so
the first launch needs right-click → *Open* (or `xattr -cr CR4PL4BS.app`).

## Tests

`RenderTest` patches every module into the matrix, renders audio offline and fails on
NaN/Inf, silence or clipping. It also checks random loop points, reverse, stretch,
live first-take recording, a feedback loop through the matrix, modulation, and
measures CPU with all modules chained (≈15 % of one core on the CI box).

## Keys

`Up/Down` select looper · `Space` play/stop · `R` record · `1…0` recall snapshot ·
`Shift+1…0` store · `Cmd+Z` undo crop/load · `Cmd+S` save · `Cmd+O` open
