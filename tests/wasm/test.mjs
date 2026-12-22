import assert from "node:assert/strict";
import { create, Point, Polygon, MultiPoint, Feature } from "../../npm/index.mjs";

const packageRoot = process.argv[2];
if (packageRoot) {
  const pkg = await import(`${packageRoot}/index.mjs`);
  const ns = await pkg.create();
  assert.equal(ns.box(0, 0, 3, 4).area, 12);
} else {
  const ns = await create();
  const square = ns.box(0, 0, 3, 4);
  assert.equal(square.area, 12);
  assert.deepEqual(square.bounds, [0, 0, 3, 4]);
  assert.equal(square.contains(new Point(1, 2)), true);
  assert.equal(new Point(2, 3).distance(new Point(5, 7)), 5);
  assert.equal(new Polygon([[0, 0], [3, 0], [3, 4], [0, 4]]).area, 12);
  assert.equal(new MultiPoint([[0, 0], [1, 1]]).geoms.length, 2);
  const feature = new Feature(new Point(1, 2), { name: "p" });
  const view = feature.geometry;
  view.setCoordinates([3, 4], 2);
  assert.equal(feature.geometry.x, 3);
  assert.equal(feature.property("name"), "p");
  const fixed = ns.Flatbush;
  const index = new fixed(2);
  index.add([0, 0, 1, 1]);
  index.add([2, 2]);
  index.finish();
  assert.deepEqual(index.search([0, 0, 1, 1]), [0]);
  assert.equal(index.collides([0.5, 0.5]), true);
  assert.equal(new ns.RBush().insert([0, 0]), 0);
  const tree = new ns.STRtree([new Point(0, 0), new Point(3, 0)]);
  assert.deepEqual(tree.query(ns.box(-1, -1, 1, 1)), [0]);
  assert.equal(tree.nearest(new Point(2.9, 0)), 1);
  const packed = square.toGeobuf();
  assert.equal(ns.fromWKB(square.toWKB()).equals(square), true);
  const line = new ns.LineString([[0, 0], [1, 1]]);
  const threePoints = new ns.LineString([[0, 0], [1, 1], [2, 2]]);
  threePoints.setCoordinates([0, 0, 2, 2, 4, 4]);
  assert.equal(threePoints.coordinates[2][0], 4);
  const pl = line.toPolyline();
  assert.equal(ns.fromPolyline(pl).type, "LineString");
  const msgpack = line.toMsgpack();
  assert.equal(ns.Geometry.fromJSON(line.toJSON()).fromMsgpack(msgpack).equals(line), true);
  assert.equal(ns.extras.densifyPolyline([[0, 0, 0], [0, 0, 3]], 1).length, 12);
  assert.equal(ns.extras.lla2enuCheap([[120, 30, 10], [120, 30, 11]]).length, 6);
  assert.ok(packed instanceof Uint8Array);
}
console.log("wasm test: OK");
