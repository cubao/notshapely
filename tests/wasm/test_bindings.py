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
    def test_invalid_wkb_counts_keep_the_target_unchanged(self):
        result = evaluate("""
const target = new ns.Point(3, 5);
const errors = [2, 3, 4, 5, 6, 7].map(code => {
  const data = Uint8Array.of(1, code, 0, 0, 0, 255, 255, 255, 255);
  return rejected(() => target.readWKB(data));
});
return [errors, target.coordinates];
""")
        self.assertEqual(result, [[True] * 6, [3, 5]])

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

    def test_instances_keep_their_constructors(self):
        result = evaluate("""
const {Point, STRtree, Flatbush, RBush} = await import("./npm/index.mjs");
const original = new ns.Point(3, 4);
const second = await create();
const latest = new second.Point(0, 0);
const firstTree = new STRtree([original]);
const otherTree = new second.STRtree([latest]);
return [
  new ns.Point(0, 0).distance(original), new Point(0, 0).distance(original),
  ns.fromWKT("POINT (0 0)").distance(original),
  second.fromWKT("POINT (3 4)").distance(latest),
  firstTree.nearest(new Point(1,1)), otherTree.nearest(new second.Point(2,3)),
  rejected(() => latest.distance(original)), Point === ns.Point,
  Flatbush === ns.Flatbush, RBush === ns.RBush,
];
""")
        self.assertEqual(result, [5, 5, 5, 5, 0, 0, True, True, True, True])

    def test_instance_boundaries_cover_copy_and_nested_constructors(self):
        result = evaluate("""
const other = await create();
const p = new ns.Point(2,3);
const poly = ns.box(1,2,3,4);
const f = new ns.Feature(p, {name: "site"});
const calls = [
  () => new other.Geometry(p),
  () => new other.Point(p),
  () => new other.Polygon(poly),
  () => new other.MultiPoint([p]),
  () => new other.LineString([[1, 1], p]),
  () => new other.MultiPolygon([poly]),
  () => new other.Feature(p),
  () => new other.GeometryCollection([p]),
  () => new other.FeatureCollection([f]),
  () => other.fromJSON(p),
  () => new other.STRtree([p]),
  () => new ns.Point(new other.Point(4, 5)),
];
const errors = calls.map(make => {
  try { make(); } catch (e) {
    return e instanceof TypeError && e.message.includes("same WASM instance");
  }
  return false;
});
const copy = new ns.Point(p);
const shape = new ns.Polygon(poly);
const transferred = other.fromWKB(p.toWKB());
const feature = other.fromJSON(f.toGeoJSON());
p.setCoordinates([4,5]);
poly.delete();
return [errors, copy.coordinates, shape.area, transferred.coordinates,
        feature.properties, new ns.Point().isEmpty, new ns.Geometry(p).coordinates,
        ns.fromJSON(p).coordinates, new ns.MultiPoint([p,copy]).coordinates];
""")
        self.assertEqual(
            result,
            [
                [True] * 12,
                [2, 3],
                4,
                [2, 3],
                {"name": "site"},
                True,
                [4, 5],
                [4, 5],
                [[4, 5], [2, 3]],
            ],
        )

    def test_tree_preserves_native_precision(self):
        result = evaluate("""
const site = new ns.Point(1.1, 2.2).setPrecision(0.25);
const tree = new ns.STRtree([site]);
site.delete();
const [snapshot] = tree.geometries;
tree.delete();
return [snapshot.precision, snapshot.coordinates];
""")
        self.assertEqual(result, [0.25, [1, 2.25]])

    def test_delete_preserves_views_and_tree_snapshots(self):
        result = evaluate("""
const parent = new ns.Feature(new ns.Point(1,2), {label:"p"});
const child = parent.geometry;
const tree = new ns.STRtree([child, parent]);
parent.delete();
parent.delete();
const original = child.coordinates;
child.setCoordinates([7,8]);
const current = child.coordinates;
const snapshot = tree.geometries;
const indexed = tree.query(ns.box(0,0,2,3), "intersects");
const index = ns.Flatbush.load([[1,2],[2,3]]);
const loaded = ns.Flatbush.fromBytes(index.data);
const bush = new ns.RBush();
for (const obj of [tree, index, loaded, bush]) {
  obj.delete();
  obj.delete();
}
return [original, current, indexed, snapshot[0].coordinates,
        snapshot[1].property("label"), rejected(() => parent.geometry),
        rejected(() => tree.size), rejected(() => index.size),
        rejected(() => loaded.size), rejected(() => bush.size)];
""")
        self.assertEqual(
            result,
            [[1, 2], [7, 8], [0, 1], [1, 2], "p", True, True, True, True, True],
        )

    def test_binary_views_and_owned_outputs(self):
        result = evaluate("""
const row = new ns.LineString([[0,0,8],[2,3,4]]);
const attrs = new ns.Feature(row, {name:"苏州", parts:[true,1,null]}, "测量");
const wkb = row.toWKB(), packed = attrs.toMsgpack(), wire = attrs.toGeobuf();
const snapshot = row.as_numpy();
const boxes = ns.Flatbush.load([[1,2],[3,4]]);
const data = boxes.data;
for (const obj of [row, attrs, boxes]) obj.delete();
function slice(bytes) {
  const padded = new Uint8Array(bytes.length + 13);
  padded.set(bytes, 7);
  return padded.subarray(7, 7 + bytes.length);
}
const target = new ns.Point();
const line = target.readWKB(slice(wkb)).coordinates;
const parsed = ns.fromWKB(Buffer.from(wkb)).coordinates;
const props = target.fromMsgpack(slice(packed)).properties;
const id = target.fromGeobuf(slice(wire)).id;
const hits = ns.Flatbush.fromBytes(slice(data)).search([0,0,2,3]);
return [[wkb, packed, wire, data].every(a => a instanceof Uint8Array),
        snapshot instanceof Float64Array, Array.from(snapshot), line, parsed, props, id, hits];
""")
        coords = [[0, 0, 8], [2, 3, 4]]
        self.assertEqual(
            result,
            [
                True,
                True,
                [0, 0, 8, 2, 3, 4],
                coords,
                coords,
                {"name": "苏州", "parts": [True, 1, None]},
                "测量",
                [0],
            ],
        )

    def test_numeric_subarrays_and_snapshot_ownership(self):
        result = evaluate("""
const a = new ns.LineString([[1,2],[3,4]]);
const before = a.as_numpy();
const xy = new Float32Array([0,1,2,3,4,5,6]).subarray(2,6);
a.setCoordinates(xy, 2);
xy[0] = 123;
const after = a.asArray();
const bad = rejected(() => a.setCoordinates(new Float64Array([0,1,2,NaN]), 2));
const saved = a.coordinates;
a.setCoordinates(new Float64Array([8,0,1,2,3,4,5,6,7]).subarray(1,7), 3);
const empty = new ns.GeometryCollection().as_numpy();
return [Array.from(before), Array.isArray(after), after, bad, saved, a.coordinates,
        empty instanceof Float64Array, empty.length];
""")
        self.assertEqual(
            result,
            [
                [1, 2, 0, 3, 4, 0],
                True,
                [2, 3, 0, 4, 5, 0],
                True,
                [[2, 3], [4, 5]],
                [[0, 1, 2], [3, 4, 5]],
                True,
                0,
            ],
        )


if __name__ == "__main__":
    unittest.main()
