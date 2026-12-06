#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 R. Luke DuBois
# tests/dist_ref.h from the author's gen~ distortion export (not in this repository: Cycling '74's export licence).
#   tools/gen_dist_ref.sh [EXPORT_DIR]     (default ../sources/lukedistortion: Distortion2.cpp, Distortion2.h, gen_dsp/)
set -e
cd "$(dirname "$0")/.."
SRC="${1:-../sources/lukedistortion}"
[ -f "$SRC/Distortion2.cpp" ] || { echo "gen_dist_ref: no $SRC/Distortion2.cpp"; exit 1; }
mkdir -p build/host
${CXX:-c++} -O1 -w -std=c++11 -DGENLIB_NO_JSON -I"$SRC" -I"$SRC/gen_dsp" -Itests -o build/host/dist_ref \
    tools/dist_ref.cpp "$SRC/Distortion2.cpp" "$SRC/gen_dsp/genlib.cpp"
build/host/dist_ref tests/dist_ref.h
echo "gen_dist_ref: tests/dist_ref.h ($(wc -c < tests/dist_ref.h | tr -d ' ') B)"
