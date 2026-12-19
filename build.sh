#!/bin/sh
# Builds the Vibe locally: sh build.sh  ->  build/<id>.wasm and build/<id>.zip
# Needs git, Node 18+ and Zig 0.13.0 on PATH (or ZIG=/path/to/zig).
set -e
cd "$(dirname "$0")"
. ./sdk.env
if [ ! -d .sdk ]; then git clone -q https://github.com/Vibe-FM-SDK/vibe-fm-sdk .sdk; fi
git -C .sdk fetch -q origin && git -C .sdk checkout -q "$SDK_REF"
rm -rf ".sdk/$FIRMWARE" && cp -r "$FIRMWARE" ".sdk/$FIRMWARE"
sh .sdk/tools/build.sh "$FIRMWARE"
mkdir -p build && cp .sdk/build/"$FIRMWARE".wasm .sdk/build/"$FIRMWARE".zip build/
node .sdk/tools/vibe-check.mjs "build/$FIRMWARE.wasm" --manifest "$FIRMWARE/firmware.json"
