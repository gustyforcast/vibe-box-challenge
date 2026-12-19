# TANGLE – a bass and drums groovebox with a patch rack (work in progress)

A Vibe built with the VIBE FM SDK for The Firmware Hub's VIBE Box Challenge.

TANGLE grooves the moment it loads. Five synthesised tracks (KICK, SNARE, HATS, CLAP, BASS) play a 16-step pattern,
and a MOD track holds two LFOs and a 16-step value lane. On the RACK page you lay cables from mod sources (LFOs,
random, the bass envelope, the kick, the MOD lane, the audio input, CV in) to destinations (bass cutoff, resonance,
pitch, tone, bite, drive and level, kick decay, snare tone, hat decay, swing). Six patch scenes on F1-F6 swap whole
cable sets mid-groove.

The bass voice has six models (ANALOG, ACID, REESE, FM, BOOM, PLUCK) and a bass FX chain (compressor, drive with a
clean low blend, cabinet voicing). Its notes also go out as CV/gate and, if switched on, as MIDI.

## Controls

| Control | What it does |
| --- | --- |
| K1 - K6 | pages: SOUND (start page), ENV, RACK, MIX, FX, SEQ |
| A | track (SEQ: step) |
| B | the sound: bass model, or drum kit on a drum track (SEQ: step value) |
| DATA | pattern 1-8, switched at the next bar |
| Encoders 1-4 | the four values on the page (SHIFT: fine); on RACK: source, destination, amount, cable |
| F1 - F6 | tracks, scenes (RACK), mutes and MIDI (MIX), CLEAR / RANDOM / COPY / PASTE / ROTATE (SEQ) |
| PLAY / STOP | start and stop (follows the DAW, a MIDI clock or Link when one runs) |
| Keys / MIDI | play the bass live |
| Pads 1-4 | kick, snare, hat, clap; on SEQ the pads are the 16 steps |
| HOME | what every control does |

Everything works without pads; touch is a shortcut (tabs, steps, cable rows).

## Play it

- **Browser:** open the [Playground](https://play.thefirmwarehub.com/) and drop the `.wasm` from the latest release onto the device.
- **DAW:** drop the `.zip` from the latest release onto the VIBE FM plugin window.

## Build it

GitHub Actions builds every push and runs `vibe-check`; a tag `v*` publishes a release with the `.wasm` and `.zip`.

Locally: install Zig 0.13.0 and Node 18+, then `sh build.sh`.

## Licence

The firmware is GPL-3.0 (see `LICENSE`). It is built with the VIBE FM SDK (Apache-2.0, Copyright 2026 Sven Trogus);
`tangle/tangle.c` follows the patterns of the SDK's examples.
