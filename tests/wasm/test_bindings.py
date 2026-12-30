"""Run public npm operations in Node and check their results from Python."""

import json
import os
import shutil
import subprocess
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
NODE = os.environ.get("NODE", "node")


def evaluate(script):
    program = (
        """
import create from "./npm/index.mjs";
const ns = await create();
function rejected(call) {
  try { call(); } catch { return true; }
  return false;
}
const result = await (async () => {
"""
        + script
        + """
})();
console.log(JSON.stringify(result));
"""
    )
    proc = subprocess.run(
        [NODE, "--input-type=module", "-e", program],
        cwd=ROOT,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    if proc.returncode:
        raise AssertionError(proc.stderr[-2000:])
    return json.loads(proc.stdout)


@unittest.skipUnless(
    shutil.which(NODE) and (ROOT / "npm/notshapely.wasm").is_file(),
    "Run make npm-test to build the WASM module",
)
class BindingTests(unittest.TestCase):
    def test_nested_coordinates_invalidate_only_ancestors(self):
        result = evaluate("""
const inner = new ns.GeometryCollection([ns.box(0, 0, 2, 1)]);
const outer = new ns.GeometryCollection([inner]);
const view = outer.geoms[0], polygon = view.geoms[0];
const read = g => [g.area, g.length, g.bounds, g.centroid.x];
const before = [read(outer), read(view)];
const copy = outer.copy();
polygon.setCoordinates([[0,0],[3,0],[3,4],[0,4],[0,0]]);
const after = [read(outer), read(view)];
const invalid = rejected(() => polygon.setCoordinates([[8,9]]));
return {before, after, invalid, current:read(outer), copy:read(copy)};
""")
        original = [2, 6, [0, 0, 2, 1], 1]
        updated = [12, 14, [0, 0, 3, 4], 1.5]
        self.assertEqual(result["before"], [original, original])
        self.assertEqual(result["after"], [updated, updated])
        self.assertTrue(result["invalid"])
        self.assertEqual(result["current"], updated)
        self.assertEqual(result["copy"], original)

    def test_root_replacement_and_invalidated_views(self):
        result = evaluate("""
const f = new ns.Feature(new ns.Point(2, 1), {x: 2});
const pt = f.geometry;
f.fromMsgpack(new ns.Feature(new ns.Point(9, 8), {x: 9}).toMsgpack());
const replaced = pt.coordinates;
pt.readWKB(new ns.Point(4, 5).toWKB());
const updated = f.geometry.coordinates;
const invalid = rejected(() => pt.fromGeobuf(new ns.FeatureCollection([f]).toGeobuf()));
const saved = f.geometry.coordinates;
f.fromMsgpack(new ns.GeometryCollection([new ns.Point(1, 1)]).toMsgpack());
return {replaced, updated, invalid, saved, stale:rejected(() => pt.x)};
""")
        self.assertEqual(result["replaced"], [9, 8])
        self.assertEqual(result["updated"], [4, 5])
        self.assertTrue(result["invalid"])
        self.assertEqual(result["saved"], [4, 5])
        self.assertTrue(result["stale"])

    def test_feature_collection_views_and_properties(self):
        result = evaluate("""
const fc = new ns.FeatureCollection([
  new ns.Feature(new ns.MultiPoint([[1, 2], [3, 4]]), {}, 42),
  new ns.Feature(new ns.Point(0, 1), {})
]);
const [first, last] = fc.geoms;
first.setProperties({length:3, label:"a", items:new Int32Array([1,2])});
first.geometry.setCoordinates([[1,2,3],[3,4,5]]);
const dimension = fc.coordinateDimension;
fc.setCoordinates([[5,6],[7,8],[9,10]]);
const invalid = rejected(() => last.readWKB(new ns.Point(1,1).toWKB()));
return [fc.type, fc.numGeometries, first.geoms.length, first.geometry.geoms.length,
        dimension, fc.hasZ, first.properties, last.geometry.coordinates, invalid,
        fc.toGeoJSON().features.map(f => f.type)];
""")
        self.assertEqual(
            result,
            [
                "FeatureCollection",
                2,
                1,
                2,
                3,
                False,
                {"length": 3, "label": "a", "items": [1, 2]},
                [9, 10],
                True,
                ["Feature", "Feature"],
            ],
        )


if __name__ == "__main__":
    unittest.main()
