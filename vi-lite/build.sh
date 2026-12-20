#!/bin/bash
# Build vi-lite.elf with the PS5 payload SDK (https://github.com/ps5-payload-dev/sdk).
# Usage: PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh
set -e
: "${PS5_PAYLOAD_SDK:?set PS5_PAYLOAD_SDK to your ps5-payload-sdk folder}"
cd "$(dirname "$0")"
"$PS5_PAYLOAD_SDK/bin/prospero-clang" -Wall -Wextra -Wno-unused-function -O2 -o vi-lite.elf vi-lite.c
ls -l vi-lite.elf
