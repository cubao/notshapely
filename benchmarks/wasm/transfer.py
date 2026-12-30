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
const line = new ns.LineString(Array.from({length:rows}, (_, i) =>
  Array.from(coords.subarray(i * 3, i * 3 + 3))));
const out = line.copy();
const wkb = line.toWKB(), packed = line.toMsgpack(), wire = line.toGeobuf();
const timings = {};
for (const [label, run] of Object.entries({
  toWKB: () => line.toWKB(),
  readWKB: () => out.readWKB(wkb),
  toMsgpack: () => line.toMsgpack(),
  fromMsgpack: () => out.fromMsgpack(packed),
  toGeobuf: () => line.toGeobuf(),
  fromGeobuf: () => out.fromGeobuf(wire),
  snapshot: () => line.as_numpy(),
  setCoordinates: () => out.setCoordinates(coords, 3),
})) {
  run();
  timings[label] = Array.from({length:7}, () => {
    const start = performance.now();
    for (let i = 0; i < 5; ++i) run();
    return (performance.now() - start) * 1000 / 5;
  });
  if (!line.equalsIdentical(out)) throw new Error(label);
}
out.delete?.();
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
