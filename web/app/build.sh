#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Build BM-1 WebAssembly engine for browser app (requires emcc).
set -e
cd "$(dirname "$0")/../.."
mkdir -p app/build/app
emcc -O2 -ffp-contract=off -std=gnu99 -Wall -Wextra -Wno-unused-function \
    -DEN_HOST -Iapp/dsp -Ibase/include \
    --no-entry -sSTANDALONE_WASM -sSTACK_SIZE=262144 -sINITIAL_MEMORY=8388608 -sFILESYSTEM=0 \
    -o app/build/app/bm.wasm web/app/bm_api.c app/dsp/bm.c
cp web/app/index.html web/app/worklet.js app/build/app/
echo "app: app/build/app ($(wc -c < app/build/app/bm.wasm) B wasm)"
