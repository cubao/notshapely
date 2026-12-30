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

`toWKB`, `toGeobuf` and `toMsgpack` return `Uint8Array`. Browser builds load
`notshapely.wasm` relative to the ESM glue module. Node and bundlers can pass a
custom Emscripten `locateFile` option to `create`.
