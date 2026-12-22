import { performance } from "node:perf_hooks";
import create from "../../npm/index.mjs";
const ns = await create();
const count = Number(process.argv[2] ?? 10000);
const points = Array.from({ length: count }, (_, i) => new ns.Point(i % 100, Math.floor(i / 100)));
const start = performance.now();
let hits = 0;
const square = ns.box(0, 0, 50, 50);
for (const point of points) hits += square.contains(point) ? 1 : 0;
const elapsed = performance.now() - start;
console.log(JSON.stringify({ implementation: "notshapely-wasm", count, hits, ms: elapsed }));
try {
  const turf = await import("@turf/boolean-point-in-polygon");
  const turfPoint = await import("@turf/helpers");
  const polygon = turfPoint.polygon([[[0, 0], [50, 0], [50, 50], [0, 0]]]);
  const t0 = performance.now();
  let turfHits = 0;
  for (const point of points) turfHits += turf.default(turfPoint.point([point.x, point.y]), polygon) ? 1 : 0;
  console.log(JSON.stringify({ implementation: "@turf/boolean-point-in-polygon", count, hits: turfHits, ms: performance.now() - t0 }));
} catch {
  console.log("optional Turf comparison skipped. Install @turf/boolean-point-in-polygon and @turf/helpers to enable it.");
}
