#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 R. Luke DuBois
# tests/flute_ref.h from STK's own Flute (tools/flute_ref.cpp). STK is not in this repository: the tag is cloned into
# build/stk (or give a checkout). Needs a C++ compiler (c++; on macOS the native one: the tests' Linux container has
# none, and the header is committed, so only regenerating needs this).
#   tools/gen_flute_ref.sh [STK_DIR]
set -e
cd "$(dirname "$0")/.."
TAG=5.0.1
STK="${1:-build/stk}"
if [ ! -f "$STK/src/Flute.cpp" ]; then
    rm -rf "$STK"
    git clone -q --depth 1 --branch "$TAG" https://github.com/thestk/stk.git "$STK"
fi
mkdir -p build/host
S="$STK/src"
${CXX:-c++} -O1 -w -std=c++11 -I"$STK/include" -Itests -o build/host/flute_ref tools/flute_ref.cpp \
    "$S/Flute.cpp" "$S/Stk.cpp" "$S/ADSR.cpp" "$S/DelayL.cpp" "$S/OnePole.cpp" "$S/PoleZero.cpp" "$S/Noise.cpp" \
    "$S/SineWave.cpp" "$S/Instrmnt.cpp" 2>/dev/null || \
${CXX:-c++} -O1 -w -std=c++11 -I"$STK/include" -Itests -o build/host/flute_ref tools/flute_ref.cpp \
    "$S/Flute.cpp" "$S/Stk.cpp" "$S/ADSR.cpp" "$S/DelayL.cpp" "$S/OnePole.cpp" "$S/PoleZero.cpp" "$S/Noise.cpp" \
    "$S/SineWave.cpp"
build/host/flute_ref tests/flute_ref.h "$TAG"
echo "gen_flute_ref: tests/flute_ref.h ($(wc -c < tests/flute_ref.h | tr -d ' ') B, STK $TAG)"
