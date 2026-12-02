#!/usr/bin/env python3
"""Writes mods/flashlight/maps/game/<map>.script for every single player map of the base game
from mods/flashlight/mounted_flashlight.txt (PROJECT_NOTES.md D-080)."""
import pathlib

MAPS = """admin alphalabs1 alphalabs2 alphalabs3 alphalabs4 caverns1 caverns2 comm1 commoutside
cpu cpuboss delta1 delta2a delta2b delta3 delta4 delta5 enpro hell1 hellhole mars_city1
mars_city2 mc_underground monorail recycling1 recycling2 site3""".split()

mod = pathlib.Path(__file__).resolve().parent.parent / "mods" / "flashlight"
source = (mod / "mounted_flashlight.txt").read_text(encoding="ascii")
out = mod / "maps" / "game"
out.mkdir(parents=True, exist_ok=True)
for name in MAPS:
    (out / (name + ".script")).write_text(source, encoding="ascii", newline="\n")
print(f"wrote {len(MAPS)} map scripts to {out}")
