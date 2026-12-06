#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 R. Luke DuBois
# tests/phaser_ref.h from the author's gen~ Phaser2 export (not in this repository: Cycling '74's export licence).
#   tools/gen_phaser_ref.sh [EXPORT_DIR]     (default ../sources/fxbank: Phaser2.cpp, Phaser2.h, gen_dsp/)
set -e
cd "$(dirname "$0")/.."
SRC="${1:-../sources/fxbank}"
[ -f "$SRC/Phaser2.cpp" ] || { echo "gen_phaser_ref: no $SRC/Phaser2.cpp"; exit 1; }
mkdir -p build/host
${CXX:-c++} -O1 -w -std=c++11 -DGENLIB_NO_JSON -I"$SRC" -I"$SRC/gen_dsp" -Itests -o build/host/phaser_ref \
    tools/phaser_ref.cpp "$SRC/Phaser2.cpp" "$SRC/gen_dsp/genlib.cpp"
build/host/phaser_ref tests/phaser_ref.h
echo "gen_phaser_ref: tests/phaser_ref.h ($(wc -c < tests/phaser_ref.h | tr -d ' ') B)"
