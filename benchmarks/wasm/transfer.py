"""Time public binary and coordinate transfers through a built npm module."""

import csv
import json
import os
from pathlib import Path
from statistics import median
import subprocess
import sys


def main():
    script = """
import {performance} from "node:perf_hooks";
import create from "./npm/index.mjs";
const ns = await create();
const rows = 4096;
const coords = Float64Array.from({length: 3 * rows}, (_, i) => i / 8);
const points = Array.from({length: rows}, (_, i) =>
  Array.from(coords.subarray(i * 3, i * 3 + 3)));
const line = new ns.LineString(points);
const shifted = points.map(([x, y, z]) => [x + 1, y - 1, z + 2]);
const wkb = line.toWKB(), packed = line.toMsgpack(), wire = line.toGeobuf();
const timings = {};
for (const [label, run, decode] of [
  ["toWKB", () => line.toWKB(), (out, data) => out.readWKB(data)],
  ["readWKB", out => out.readWKB(wkb)],
  ["toMsgpack", () => line.toMsgpack(), (out, data) => out.fromMsgpack(data)],
  ["fromMsgpack", out => out.fromMsgpack(packed)],
  ["toGeobuf", () => line.toGeobuf(), (out, data) => out.fromGeobuf(data)],
  ["fromGeobuf", out => out.fromGeobuf(wire)],
  ["snapshot", () => line.as_numpy()],
  ["setCoordinates", out => out.setCoordinates(coords, 3)],
]) {
  // Start each case with different coordinates, including every Z value.
  // Validate the warmup result before timing repeated calls on that target.
  const out = new ns.LineString(shifted);
  if (line.equalsIdentical(out)) throw new Error("invalid transfer fixture");
  const value = run(out);
  if (decode) {
    if (!(value instanceof Uint8Array) || !value.length) throw new Error(label);
    decode(out, value);
  }
  if (label === "snapshot") {
    if (!(value instanceof Float64Array) || value.length !== coords.length ||
        !value.every((v, i) => v === coords[i])) throw new Error(label);
  } else if (!line.equalsIdentical(out)) throw new Error(label);
  timings[label] = Array.from({length:7}, () => {
    const start = performance.now();
    for (let i = 0; i < 5; ++i) run(out);
    return (performance.now() - start) * 1000 / 5;
  });
  out.delete?.();
}
line.delete?.();
console.log(JSON.stringify({rows, timings}));
"""
    data = json.loads(
        subprocess.check_output(
            [os.environ.get("NODE", "node"), "--input-type=module", "-e", script],
            cwd=Path(__file__).resolve().parents[2],
        )
    )
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["operation", "rows", "median_us"])
    for name, samples in data["timings"].items():
        writer.writerow([name, data["rows"], round(median(samples), 2)])


if __name__ == "__main__":
    main()
