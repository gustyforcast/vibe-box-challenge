# VIBE Box Challenge entry (work in progress)

A Vibe built with the VIBE FM SDK for The Firmware Hub's VIBE Box Challenge.

## Play it

- **Browser:** open the [Playground](https://play.thefirmwarehub.com/) and drop the `.wasm` from the latest release onto the device.
- **DAW:** drop the `.zip` from the latest release onto the VIBE FM plugin window.

## Build it

GitHub Actions builds every push and runs `vibe-check`; a tag `v*` publishes a release with the `.wasm` and `.zip`.

Locally: install Zig 0.13.0 and Node 18+, then `sh build.sh`.

## Licence

The firmware is GPL-3.0 (see `LICENSE`). It is built with the VIBE FM SDK (Apache-2.0, Copyright 2026 Sven Trogus);
`my-vibe/my-vibe.c` started from the SDK's `examples/hello`.
