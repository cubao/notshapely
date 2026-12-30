# Architecture

A geometry has one authoritative representation, the C++17 [Mapbox GeoJSON node](../src/notshapely/include/mapbox/geojson.hpp). Python and JavaScript share its geometry algorithms and binary codecs. Each binding owns the conversions and lifetimes for its runtime.

```mermaid
flowchart TD
    Python["Python and NumPy"] --> NB["nanobind"]
    JS["JavaScript and TypeScript"] --> WASM["Embind and WebAssembly"]
    NB --> Node["Mapbox node tree"]
    WASM --> Node
    Node --> XY["Planar operations and cached indexes"]
    Node --> Rows["Coordinate sequences and ragged arrays"]
    Node --> IO["GeoJSON, MessagePack, Geobuf, WKT and WKB"]
```

## Where a change belongs

| Concern | Start here | Responsibility |
| --- | --- | --- |
| Data model | [mapbox/geojson.hpp](../src/notshapely/include/mapbox/geojson.hpp), [api.hpp](../src/notshapely/include/api.hpp) | Geometry kinds, feature wrappers, ordered fields, typed setters and ownership |
| Geometry | [operations.hpp](../src/notshapely/include/operations.hpp), [accessors.hpp](../src/notshapely/include/accessors.hpp), [line_distance.hpp](../src/notshapely/include/line_distance.hpp) | XY predicates, overlay, measurements, projections and reusable query state |
| Coordinate editing | [coordinates.hpp](../src/notshapely/include/coordinates.hpp), [transform.hpp](../src/notshapely/include/transform.hpp), [ragged.hpp](../src/notshapely/include/ragged.hpp) | Row order, dimensions, ring closure and offsets |
| Codecs | [geojson_io.hpp](../src/notshapely/include/geojson_io.hpp), [interchange.hpp](../src/notshapely/include/interchange.hpp), [geobuf](../src/notshapely/include/geobuf/) | Ordered JSON and MessagePack, WKT and WKB, direct Geobuf reads and writes |
| Python | [bindings/main.cpp](../src/notshapely/bindings/main.cpp), [bindings](../src/notshapely/bindings/) | Export functions and methods over the same kernels, adapt Python types and build NumPy results |
| JavaScript | [wasm.cpp](../src/notshapely/wasm.cpp), [bindings.mjs](../npm/bindings.mjs), [index.mjs](../npm/index.mjs) | Bind native handles, wrap them per runtime and initialize the module |

Keep Python dependencies outside [the core](../src/notshapely/include/). The Python package re-exports the extension. Boost.Geometry supplies internal XY algorithms. Convert their geometry results back to Mapbox values before returning to a binding. [Dependencies](dependencies.md) records the source revisions and the update procedure for vendored headers.

## What owns the data

A node holds a variant of point or sequence storage, child nodes, or an empty value. A Feature owns one geometry slot, which may be null. A FeatureCollection owns Feature nodes. Ordered `jsoncons::ojson` fields preserve property order. Native geometry results can defer creating `type` and `coordinates` until serialization or the first property write. Use `writable_fields()` before adding foreign members to a deferred node.

| Value returned to a caller | Relationship to its source |
| --- | --- |
| Python `feature.geometry()` | A read-only coordinate view. It keeps the Feature alive and follows geometry replacements. Custom property edits go to the owner. A null geometry returns `None`. |
| Python collection indexing | An independent child value. To edit the original geometry, use its setter or update the coordinates on the parent. |
| Python `properties()` and `custom_properties()` | Detached Python values. |
| Python `_properties_()` and `_custom_properties_()` | [Live ordered JSON handles](../src/notshapely/bindings/properties.hpp). Each handle owns the root or retains its owner and resolves keys and indices on access. |
| Python `obj.as_numpy()` | An independent, read-only N×3 float64 snapshot. The ndarray retains its allocation through a capsule. Missing Z is zero. |
| JavaScript Feature and collection children | A shared root with a path of parent kinds and indices. Replacing an ancestor preserves a path only while its kinds and positions remain valid. Multipart coordinate components are copies. |
| JavaScript typed array results | Independent snapshots. An Embind memory view is borrowed only for the synchronous copy. |
| `STRtree` entries | Snapshots taken at construction. The returned indices refer to original input positions. Rebuild the tree after editing inputs. |

### Following an edit

A getter can populate a [geometry cache](../src/notshapely/include/operations.hpp) with measurements, a projected shape, a line index or a polygon query. A value copy can share this cache while the two values agree. Setters validate inputs and replace the affected geometry, detaching cached coordinates before writing. A JavaScript child edit also clears caches on its ancestors. An independent copy keeps its original coordinates and results.

The core can answer some measurements without allocating a cache. Points have zero length, lines and points have zero area, and a point or a two-vertex line gives its bounds directly. The Python bindings call these same getters for scalar properties and arrays. Other inputs enter the cached traversal only when needed.

For example, read a JavaScript collection's area and then move a vertex through a child view. The next area read must use the new vertex. A snapshot taken before the edit must still report the original area. The [WASM tests](../tests/wasm/test_bindings.py) cover this path and the [Python tests](../tests/test_coordinate_updates.py) cover failed updates, prepared geometries and snapshot lifetimes.

## Following an array call

1. [Array dispatch](../src/notshapely/bindings/arrays.hpp) distinguishes native scalars from object arrays. NumPy determines broadcast shape. [Strided buffers](../src/notshapely/bindings/buffers.hpp) retain exporters and read slots in logical C order, including reversed, unaligned and zero-stride views.
2. A numeric loop can reuse the same output address range for the lifetime of its private NumPy result. An input object's resolved node is safe to reuse only within a native chunk. After checking Python signals between chunks, reacquire borrowed nodes and prepared queries. Object conversions such as a tolerance's `__float__` can change either operand.
3. The core evaluates the geometry operation. Repeated point-in-polygon queries can reuse [edge stripes](../src/notshapely/include/polygon_query.hpp). Long lines can use [blocks of segments](../src/notshapely/include/line_index.hpp) to skip distant sections.
4. The binding writes to the final NumPy buffer. A fresh object array uses a contiguous, writable buffer. Each slot takes ownership of its result and releases the initial `None`. If an operation fails partway through, NumPy releases the completed slots. Geometry results get independent wrappers. An `out` argument, where supported, receives the completed result so it can overlap an input.

`dwithin` and `equals_exact` convert numeric thresholds to native doubles before broadcasting. A row of thresholds stays a row even when compared with a column of geometries. The binding chooses a constant stride or a multidimensional reader once per call. Both readers support unaligned memory. Object thresholds keep their lazy conversion so a missing geometry can skip the conversion entirely.

[Point predicate bindings](../src/notshapely/bindings/predicates.hpp) specify which operand is the point and whether a polygon boundary counts. For example, `covers(polygon, point)` and `covered_by(point, polygon)` both include the boundary. If a pair does not match the fast path, the original predicate receives both operands in their original order.

[Set reductions](../src/notshapely/include/aggregate.hpp) skip missing values and combine adjacent inputs in a balanced tree. The Python binding moves a requested axis to the last dimension and reads each row directly through its strides. Omitting the axis reads all slots in C order. A stack holds at most one intermediate geometry for each completed subtree size. For seven inputs, the final operation combines the first four inputs as a group with the last three as a group. Keeping this order preserves vertex order and floating-point rounding. Each overlay can borrow an existing XY projection. Otherwise the reduction uses two temporary projections so a single pass leaves no new projected shapes on input geometries.

WKT, WKB and GeoJSON readers keep their original NumPy layout and produce an independent geometry per valid slot. Missing or ignored invalid entries become `None`. The same [object array writer](../src/notshapely/bindings/arrays.hpp) handles strings such as `relate` results. Counts use the numeric writer, with an overflow check when converting native coordinate counts to NumPy int32.

The [WKB reader](../src/notshapely/include/interchange.hpp) checks coordinate, ring and member counts against the remaining bytes before reserving storage. Each ring needs at least its coordinate count. The smallest collection member needs a five-byte header and a four-byte count. Dividing the remaining length by the minimum size keeps the check valid on 32-bit WebAssembly.

The WKB writer uses the same traversal to size the result and fill it. In native byte order, a three-dimensional sequence can be copied as one block. A two-dimensional sequence needs only the first 16 bytes of each XYZ position. Byte copies allow a coordinate block to start immediately after a header at any alignment.

For `get_coordinates`, the native code counts rows, allocates the buffers and fills coordinates and optional source indices before calling Python. This keeps a geometry replacement during a Python allocation from invalidating the row count. A capsule transfers ownership to NumPy. The resulting arrays are writable and independent of the geometry.

Coordinate callbacks have a different lifetime. [The binding](../src/notshapely/bindings/transform.hpp) owns copies of all input nodes before calling Python. `transform` processes a coordinate matrix with a fixed shape. `transform_coordseq` processes one sequence at a time and can change its length. The [tutorial](../src/notshapely/tutorial.md) covers dimensions, missing heights and ring rules.

## Choosing an index

| Task | Implementation | Result |
| --- | --- | --- |
| Query geometry predicates or nearest matches | [STRtree](../src/notshapely/include/strtree.hpp) | Geometry IDs after any requested exact filter. The Python [tree binding](../src/notshapely/bindings/tree.hpp) builds batch rows in query order. |
| Search rectangles | [Flatbush and RBush](../src/notshapely/include/extras/spatial.hpp) | Static and mutable rectangle indexes that share [packed tree code](../src/notshapely/include/packedrtree.hpp). |
| Read selected features from a Geobuf collection | [GeobufIndex](../src/notshapely/include/geobuf/index.hpp) | Candidate feature numbers, ID lookup and offset-based decoding from bytes or a read-only file mapping. |

Geobuf indexing scans feature offsets and decodes one feature at a time. File and memory builds emit the same index format. Loading validates replacement state before discarding the current mapping. A bounding-box hit is a candidate. Decode and apply an exact geometry predicate when the application needs one. See [spatial indexes](spatial-indexes.md) for format and lifetime details.

## Verifying a change

- Exercise behavior from Python. For differential tests, parse the same WKT independently in each library and compare individual results. Record intentional differences in [compatibility](compatibility.md).
- Run `make lint` and `make test` before committing. Run `make npm-test` for shared core or WASM changes. The [npm guide](../npm/README.md) explains instance ownership and handle disposal.
- Run `make benchmark` for local comparisons. Follow [the measurement procedure](benchmarks.md) when updating published tables.
- After changing bindings, inspect the generated `_core/__init__.pyi` and `_core/extras.pyi`. Run `make package` and check the wheel for both files and `py.typed`. Use `make npm-pack` to test the installed npm tarball.
