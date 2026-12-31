# @cubao/notshapely

Planar geometry backed by the notshapely C++17 core compiled to WebAssembly.
The JavaScript classes keep their geometry in WASM. Collection children are
path views into the same C++ object, so editing a Feature geometry does not
round-trip the complete GeoJSON value through JavaScript.

Spatial indexes include `STRtree`, `Flatbush` and `RBush`.

```js
import create, { Point, Polygon } from "@cubao/notshapely";
const ns = await create();
const square = ns.box(0, 0, 3, 4);
console.log(square.area); // 12
console.log(square.contains(new Point(1, 2)));
console.log(new Polygon([[0, 0], [3, 0], [3, 4], [0, 0]]).toWKT());
```

Call `await create()` before using a named constructor. Named imports refer
to the first initialized module. Each subsequent call returns an independent
set of constructors. Keep the operands of one operation in the same instance.
Passing a geometry handle from a different instance to a constructor,
collection or binary operation raises a `TypeError`. Use
`second.fromWKB(firstGeometry.toWKB())` to transfer a geometry, or
`second.fromJSON(firstFeature.toGeoJSON())` to include feature properties.
Within one instance, `new ns.Point(point)` and `point.copy()` both return
independent copies.

Geometry objects, child views and indexes own native handles. Call `delete()`
when finished, especially inside long loops. Repeated calls are safe.
A live child keeps its shared root alive even after the parent handle is
released. An STRtree retains its own snapshot, so you can release the input
objects after construction. Runtimes with `FinalizationRegistry` also
reclaim forgotten handles during garbage collection, with no timing guarantee.

```js
const site = new ns.Point(1, 2);
const tree = new ns.STRtree([site]);
try {
  console.log(tree.nearest(site)); // 0
} finally {
  tree.delete();
  site.delete();
}
```

For a `FeatureCollection`, `.geoms` returns live Feature views. For a Feature,
`.geometry` and `.geoms[0]` refer to its geometry. A GeometryCollection also
returns live children. Parts extracted from a MultiPoint, MultiLineString or
MultiPolygon are independent values. Use `copy()` to retain an independent
snapshot of any view.

```js
const group = new ns.GeometryCollection([ns.box(0, 0, 2, 1)]);
const polygon = group.geoms[0];
console.log(group.area); // 2
polygon.setCoordinates([[0, 0], [3, 0], [3, 4], [0, 4], [0, 0]]);
console.log(group.area); // 12
```

Changing coordinates or decoding into a view refreshes the measurements of
all enclosing collections. After a parent is replaced, an existing view
follows the same position if its parent types and indices still exist.
Accessing an invalid path raises an error. A FeatureCollection only accepts
Features. A Feature geometry or GeometryCollection member must remain a
geometry. A Feature may also have a null geometry.

Use `geometry.setCustomProperty("source", "survey")` to write one foreign
member and `geometry.setCustomProperties({ label: "A" })` to merge several.
The latter checks all keys before applying changes. Reserved GeoJSON members
such as `type` and `coordinates` on a Point cannot be overwritten.

`toWKB`, `toGeobuf`, `toMsgpack` and `Flatbush.data` return independent
`Uint8Array` values. You can pass a `Uint8Array.subarray()` or Node `Buffer`
to the binary readers. Byte offsets and lengths are respected.

`as_numpy()` returns a flat `Float64Array` snapshot of XYZ triples, with zero
for missing Z. `asArray()` returns the same values in an ordinary JavaScript
array. For large edits, pass a flat `Float32Array` or `Float64Array` to
`setCoordinates(values, dimension)`. The setter copies the values. Returned
arrays remain usable after the geometry changes or is released.

Browser builds load
`notshapely.wasm` relative to the ESM glue module. Node and bundlers can pass a
custom Emscripten `locateFile` option to `create`.
