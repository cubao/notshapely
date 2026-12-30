# @cubao/notshapely

Planar geometry backed by the notshapely C++17 core compiled to WebAssembly.
The JavaScript classes keep their geometry in WASM. Collection children are
path views into the same C++ object, so editing a Feature geometry does not
round-trip the complete GeoJSON value through JavaScript.

Use `geometry.setCustomProperty("source", "survey")` to write one foreign
member and `geometry.setCustomProperties({ label: "A" })` to merge several.
The latter checks all keys before applying changes. Reserved GeoJSON members
such as `type` and `coordinates` on a Point cannot be overwritten.

Spatial indexes include `STRtree`, `Flatbush` and `RBush`.

```js
import create, { Point, Polygon } from "@cubao/notshapely";
const ns = await create();
const square = ns.box(0, 0, 3, 4);
console.log(square.area); // 12
console.log(square.contains(new Point(1, 2)));
console.log(new Polygon([[0, 0], [3, 0], [3, 4], [0, 0]]).toWKT());
```

`toWKB`, `toGeobuf` and `toMsgpack` return `Uint8Array`. Browser builds load
`notshapely.wasm` relative to the ESM glue module. Node and bundlers can pass a
custom Emscripten `locateFile` option to `create`.
