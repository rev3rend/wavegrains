#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 R. Luke DuBois
"""docs/synthaccess/Wavegrains.json (the MIDItoSpeech sidecar) against the firmware: the file is the one
tools/gen_synthaccess.c makes now; every CC the firmware sends (params.c PRM_CC and the three switches) is there,
with its words; a few spot checks of what is said; words only (no symbols the reader's rules bar).
  tests/synthaccess_check.py build/host/gen_synthaccess docs/synthaccess/Wavegrains.json firmware/app/params.c"""
import json
import re
import subprocess
import sys

gen, path, params = sys.argv[1], sys.argv[2], sys.argv[3]
fresh = subprocess.run([gen], capture_output=True, text=True, check=True).stdout
committed = open(path).read()
failed = 0


def check(what, ok):
    global failed
    print(f"{what:<66} {'ok' if ok else 'FAIL'}")
    failed += not ok


check("the sidecar is current (as gen_synthaccess makes it now)", fresh == committed)
dev = json.loads(committed)["device"]
src = open(params).read()
table = re.search(r"PRM_CC\[NPRM\] = \{(.*?)\};", src, re.S).group(1)
ccs = sorted(int(n) for n in re.findall(r"= (\d+)", table)) + [80, 107, 108]
check(f"every CC the firmware sends is in it ({len(ccs)})", sorted(int(k) for k in dev["CC"]) == sorted(ccs))
cc = dev["CC"]


def said(n, v):                                  # what MIDItoSpeech says for CC n at value v
    e = cc[str(n)]
    i = max(j for j, s in enumerate(e["split"]) if s <= v)
    return e["label"] + " " + e["enum"][i]


check("CC 24 85: \"grains pitch plus 8 semitones\"", said(24, 85) == "grains pitch plus 8 semitones")
check("CC 25 0 / 64 / 127: density regular 130 / off / random 65.4 grains per second",
      said(25, 0) == "grains density regular 130 grains per second" and said(25, 64) == "grains density off" and
      said(25, 127) == "grains density random 65.4 grains per second")
check("CC 114 127: \"distortion squish 5.0 to 1\"", said(114, 127) == "distortion squish 5.0 to 1")
check("CC 9 (quality) as its names", cc["9"]["enum"] == ["high", "mid", "lo fi", "tape"])
check("CC 117: \"distortion insert\", its names", cc["117"]["label"] == "distortion insert" and
      cc["117"]["enum"] == ["off", "pre grains", "post"])
check("FREEZE, ARP, HOLD: on / off", all(cc[str(n)]["data"] == "offon" for n in (80, 107, 108)))
words = " ".join(e["label"] + " " + " ".join(e.get("enum", [])) for e in cc.values())
check("words only (no symbols the reader's rules bar)", not re.search(r"[/|><*_=#\[\]{}~^@&$+%]", words))
sys.exit(1 if failed else 0)
