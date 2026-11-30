#!/usr/bin/env python3
"""Generate samples/big.plt: an Archimedean spiral with more than 50,000 pen-down segments."""
import math
from pathlib import Path

SAMPLES = 60_000
TURNS = 80.0
INNER_RADIUS = 200  # plotter units; keeps neighbouring rounded points distinct near the centre
MAX_RADIUS = 5600  # 140 mm at 40 units per millimetre
CENTER = 6000
POINTS_PER_COMMAND = 100
MIN_SEGMENTS = 52_000

points = []
last = (CENTER, CENTER)
for i in range(1, SAMPLES + 1):
    t = i / SAMPLES
    angle = t * TURNS * 2.0 * math.pi
    radius = INNER_RADIUS + t * (MAX_RADIUS - INNER_RADIUS)
    point = (round(CENTER + radius * math.cos(angle)), round(CENTER + radius * math.sin(angle)))
    if point != last:
        points.append(point)
        last = point

if len(points) < MIN_SEGMENTS:
    raise SystemExit(f"only {len(points)} distinct points, need {MIN_SEGMENTS}")

out = Path(__file__).with_name("big.plt")
with out.open("w", encoding="ascii", newline="\n") as handle:
    handle.write(f"IN;SP1;\nPU{CENTER},{CENTER};\n")
    for start in range(0, len(points), POINTS_PER_COMMAND):
        chunk = points[start : start + POINTS_PER_COMMAND]
        handle.write("PD" + ",".join(f"{x},{y}" for x, y in chunk) + ";\n")
    handle.write("PU0,0;\n")

print(f"Wrote {out} ({len(points)} cut segments)")
