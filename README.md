# notshapely

A Python library for planar geometry with a Shapely-style API.

[Get started](src/notshapely/tutorial.md) · [Shapely compatibility](docs/compatibility.md) · [Benchmarks](docs/benchmarks.md) · [Architecture](docs/architecture.md) · [Dependencies](docs/dependencies.md)

## Install

Use Python 3.9 or later. NumPy is the only runtime dependency. The wheel includes the geometry engine, so you can use it without installing Shapely or GEOS.

```sh
python3 -m pip install notshapely
```

The [tutorial and migration guide](src/notshapely/tutorial.md) covers Shapely and pybind11-geobuf. Run `python3 -m notshapely` to read the installed version in your terminal, or save the Markdown for offline use.

```sh
python3 -m notshapely > tutorial.md
```

### JavaScript and WebAssembly

The same C++17 core is available as the npm package [`@cubao/notshapely`](https://www.npmjs.com/package/@cubao/notshapely). It uses direct Embind bindings and keeps geometry objects in WASM. Feature and collection children are path views into the same C++ tree, so a coordinate edit through a child view updates its owner without serializing the full GeoJSON value.

```sh
npm install @cubao/notshapely
```

```js
import create, { Point, Feature } from "@cubao/notshapely";

const ns = await create();
const region = ns.box(0, 0, 3, 4);
const site = new Point(1, 2);
const feature = new Feature(site, { name: "origin" });
const view = feature.geometry;
try {
  console.log(region.area); // 12
  console.log(region.contains(site)); // true
  view.setCoordinates([2, 3], 2);
} finally {
  for (const handle of [view, feature, site, region]) handle.delete();
}
```

Binary encoders return independent `Uint8Array` values. See the [npm guide](npm/README.md) for multiple WASM instances, handle lifetimes, collection edits and typed arrays. Run `make npm-test` for the local regression suite and `make npm-benchmark` for the optional Turf comparison.

## From coordinates to geometries and features

Pass a NumPy array or a list of coordinates directly to the geometry constructor. The same rows can represent a path, a set of points or a polygon, so choose the geometry type before adding properties with `Feature`.

```python
import numpy as np
import notshapely as ns

arr = np.array([[0, 0], [3, 0], [3, 2], [0, 2]], dtype=float)
point = ns.Point(arr[0])
line = ns.LineString(arr)
poly = ns.Polygon(arr)  # Closes the ring automatically.
f = ns.Feature(poly, {"name": "lot A"}).id(7)

assert line.length == 8
assert f.geometry().area == ns.area(f) == 6
assert f.geometry().contains(ns.Point(1, 1))
assert ns.intersection(f, poly).equals(poly)
assert ns.MultiPoint(arr).convex_hull.equals(poly)
assert ns.points(arr).shape == (4,)
```

See [constructing geometries from arrays](src/notshapely/tutorial.md#constructing-geometries-from-arrays) for XYZ, holes and batches.

## Planar operations

Module functions and object methods share the same C++ implementation. A function that accepts a geometry can also use the geometry of a Feature. Constructive operations return independent geometries without the input feature's properties. Planar calculations use XY and leave the input XYZ coordinates intact.

- Geometry attributes include `area`, `length`, `bounds`, `centroid`, `convex_hull`, `envelope`, `is_empty` and `is_valid`.
- Methods include `distance`, `intersects`, `disjoint`, `contains`, `within`, `covers`, `covered_by`, `equals`, `intersection`, `union`, `difference` and `symmetric_difference`.

The library builds Boost.Geometry representations on demand. It caches area, length, bounds and centroid separately. Subsequent reads take constant time, and each centroid read returns an independent Point. Replacing coordinates or geometry, or calling `destroy_prepared`, invalidates the cache. Editing properties preserves it.

Many measurements, predicates and set operations broadcast over lists and NumPy object arrays. See [Shapely compatibility](docs/compatibility.md) for supported arguments, differences and tests.

```python
import notshapely as ns

sites = ns.points([0, 1, 2], [0, 1, 2])
region = ns.box(-0.5, -0.5, 1.5, 1.5)
assert ns.contains(region, sites).tolist() == [True, True, False]
tree = ns.STRtree(sites)
assert tree.query(region, predicate="contains").tolist() == [0, 1]
assert ns.from_wkb(region.wkb).equals(region)
```

## Google Polyline

Use `ns.to_polyline` or `g.to_polyline()` with a Point, a LineString or a Feature containing either. The default is Google's two-dimensional format with `precision=5`. To retain Z, supply `z_precision` when encoding and decoding. Both precision arguments accept integers from 0 to 11.

```python
import notshapely as ns

line = ns.LineString([(121.473701, 31.230401, 4.25), (121.474, 31.231, -2.5)])
options = dict(precision=6, z_precision=2)
text = line.to_polyline(**options)
assert ns.from_polyline(text, **options).coordinates() == line.coordinates()
```

The two-dimensional format encodes deltas in Y, X order. The three-dimensional extension uses Y, X, Z and requires a decoder that follows the same convention. The string carries no dimension, precision or CRS metadata. See [Google Polyline](src/notshapely/tutorial.md#google-polyline).

## Local coordinates and GCJ-02

The functions `lla2enu_cheap`, `enu2lla_cheap`, `wgs84_to_gcj02` and `gcj02_to_wgs84` in `notshapely.extras` accept a point, an array with a final dimension of 2 or 3, a geometry, a Feature or a FeatureCollection. Functions return a new array or object. The corresponding methods update the object and return `self`.

```python
import numpy as np
import notshapely as ns
from notshapely import extras as tf

lla = np.array([[121.5, 31.2, 14.2], [121.505, 31.223, 84.5]])
anchor = lla[0]
enu = tf.lla2enu_cheap(lla, anchor_lla=anchor)
np.testing.assert_allclose(tf.enu2lla_cheap(enu, anchor), lla)

fc = ns.FeatureCollection([ns.Feature(ns.LineString(lla), {"id": 7})])
local = tf.lla2enu_cheap(fc, anchor)
local.enu2lla_cheap(anchor).wgs84_to_gcj02().gcj02_to_wgs84()
np.testing.assert_allclose(local.as_numpy(), fc.as_numpy(), rtol=0, atol=1e-10)
```

Pass longitude before latitude. Local ENU uses fixed scale factors at the anchor to express east, north and up in metres over a small area. GCJ-02 conversion applies the formula to every point and preserves Z, regardless of location. See the [coordinate conventions](src/notshapely/tutorial.md#local-coordinates-and-gcj-02) and [numerical error measurements](docs/coordinate-transforms.md).

## Array operations in extras

Use [point hulls and polyline densification](src/notshapely/tutorial.md#point-hulls-and-polyline-densification) to select original rows by XY or interpolate between vertices. The [3D coordinate functions](src/notshapely/tutorial.md#3d-coordinate-frames) convert between WGS84 longitude, latitude and altitude (LLA), Earth-centered Earth-fixed coordinates (ECEF) and local east, north and up (ENU).

```python
import numpy as np
from notshapely import extras

points = np.array([[0, 0], [3, 0], [3, 3], [0, 3], [1, 0.2], [1.5, 1]])
seed = extras.convex_hull_indexes(points)
outline = extras.concave_hull(points, convex_hull_indexes=seed)
closed = np.vstack([outline, outline[0]])
dense = extras.densify_polyline(closed, max_gap=0.5)
```

## GeoJSON and Geobuf

```python
import notshapely as ns

f = ns.Feature().geometry(ns.Point(1, 2, 3)).properties({"name": "Shanghai"}).id(7)
data = f.to_geobuf()
copy = ns.Feature().from_geobuf(data)
coords = copy.as_numpy()
ns.FeatureCollection([f]).dump("points.pbf")
ns.GeobufIndex.indexing("points.pbf", "points.idx")
index = ns.GeobufIndex()
index.mmap_init("points.idx", "points.pbf")
assert index.decode_feature_of_id("7").properties("name") == "Shanghai"
assert index.query([0, 0], [2, 3]) == {0}
```

Most getters take no arguments, and setters return the object for chaining. `feature.properties(key)` reads one property, while `feature.properties([key1, key2])` returns values in the requested order. Use `feature.properties(key, value)` to set a property, and pass `None` to delete it. Missing keys return `None`. `properties()` and `custom_properties()` return Python snapshots. `feature.geometry()` returns a live `GeometryView`, so its custom properties update the feature. The view is read-only for coordinates, `set_coordinates`, `transform` and `affine`.

The lower-level `_properties_()` and `_custom_properties_()` methods return [live `ojson` references](src/notshapely/tutorial.md#working-with-features). Nested handles follow the same key or index path after a replacement. Assigning `None` through a handle stores JSON null. Use `del` to remove a key. `ojson[key]` keeps the C++ JSON value and `ojson[key]()` or `ojson[key].value()` converts it to Python. Custom views filter reserved GeoJSON members, and reading or writing a reserved member raises `KeyError`. `as_numpy()` returns a read-only N×3 float64 snapshot. It fills missing Z values with zero and flattens components in order.

`ojson.get(key, default=None)` follows the same C++ value-handle rule for an existing key and returns the supplied default for a missing key. `ojson.copy()` and `.copy()` on geometries, features and feature collections return independent value copies. `GeometryView.copy()` materializes an independent geometry.

`to_json()` and `from_json()` use strings. The MessagePack and Geobuf methods use bytes. `load()` and `dump()` recognize `.json`, `.geojson`, `.mpk`, `.msgpack`, `.pbf` and `.geobuf`. Geobuf uses a single coordinate dimension and encodes numeric IDs as int64 for compatibility with pybind11-geobuf. A LinearRing is a polygon component in Geobuf, and encoding accepts open rings that are closed when decoded. Spatial queries return the indices of features whose bounding boxes intersect the window.

### Update coordinates for each frame

Geometry, Feature and FeatureCollection methods preserve feature IDs, properties and collection structure. To apply a sequence of absolute poses, start each frame from the same snapshot.

```python
import numpy as np
import notshapely as ns

fc = ns.FeatureCollection([ns.Feature(ns.Point(1, 2, 3), {"name": "a"})])
xyz = fc.as_numpy()
for dx in (1, 2, 3):
    T = np.eye(4)
    T[0, 3] = dx
    fc.set_coordinates(xyz @ T[:3, :3].T + T[:3, 3])
    data = fc.to_geobuf(precision=3, only_xy=True)
```

- `obj.set_coordinates(a)` writes finite N×2 or N×3 coordinates in snapshot order. The column count selects XY or XYZ. Match the original row count. The first and last XY coordinates of each closed ring must still match. A failed shape, finiteness or closure check leaves the object unchanged. The module function `ns.set_coordinates(obj, a)` returns a copy for a single geometry and ignores the third column for ordinary 2D geometries, following Shapely.
- `obj.affine(T)` and `obj.transform(T)` left-multiply each homogeneous column vector by a 4×4 matrix. Its last row must be `[0, 0, 0, 1]`. Repeated calls accumulate transformations.
- `obj.transform(lambda pt: pt + [1, 2, 3])` passes each point as a NumPy array of shape `(3,)` and expects a three-component result. Both forms treat missing Z as zero and promote XY to XYZ if they produce a nonzero Z. The top-level `ns.transform` takes an array callback.
- `obj.custom_properties()` returns a copy of the current object's foreign members. Pass a dictionary to replace them, or pass a key, a key sequence, or a key and value to read, set, or delete members. A Feature stores `properties()` and `id()` separately. JSON, MessagePack and Geobuf preserve foreign members. Coordinate changes leave user-supplied `bbox` values untouched. Use `from_json` to read a full feature. The top-level `ns.from_geojson` extracts its geometry.

### Geobuf precision and in-memory indexes

```python
import notshapely as ns

f = ns.Feature(ns.Point(1, 2, 3)).id(7)
fc = ns.FeatureCollection([f])
data = fc.to_geobuf(precision=7, round_z=2)
idx = ns.GeobufIndex.indexing(data)
assert isinstance(idx, bytes)
index = ns.GeobufIndex()
index.init(idx, data)
assert index.decode_feature_of_id("7").id() == 7
```

`to_geobuf` and `dump` accept `precision=8`, `only_xy=False` and `round_z=None`. Precision caps decimal places at an integer from 0 to 18. Scaled coordinates outside the encodable range raise an error. `only_xy` drops Z and `round_z` rounds Z separately before encoding. Mixed dimensions may introduce zero padding.

The standalone `ns.Encoder(max_precision=10**6)` takes a decimal scale factor and accepts a geometry, feature, collection or dictionary. Compare decoded values when exchanging data with pybind11-geobuf. Property order and encoded bytes can differ.

`GeobufIndex.indexing_bytes(data)` and `indexing(data)` both return bytes. For spatial queries alone use `init(idx)`. For random access use `init(idx, data)`, which also stores a copy of the data in C++. File builds map the input and decode one feature at a time. Use `mmap_init(index_path, data_path)` to query and decode from files. If a load fails, the previous index and data remain usable.

Existing Geobuf `.idx` files still open with their matching `.pbf` files. To use [Hilbert ordering](docs/spatial-indexes.md#geobuf-indexes) on an older index, rebuild just the `.idx` file. Feature numbers and IDs stay the same.

## Spatial queries and indexes

`contains_xy(poly, xy)` excludes the polygon boundary. `intersects_xy(poly, x, y)` includes it. Both broadcast geometries against separate X and Y inputs or the leading axes of an `(..., 2)` array. For example, `ns.contains_xy(polygons[:, None], xy)` checks every polygon against every row of an N×2 array. Repeated queries reuse polygon edges indexed by Y interval until the geometry changes or you call `destroy_prepared`.

```python
from notshapely.extras import Flatbush, RBush

items = [(0, 0), (2, 2, 4, 4)]
fixed = Flatbush.load(items)
assert fixed.search((1, 1, 3, 3)) == [1]
ids, offsets = fixed.search_batch([(0, 0), (1, 1), (3, 3)])
assert ids.tolist() == [0, 1] and offsets.tolist() == [0, 1, 1, 2]
assert Flatbush.from_bytes(fixed.data).neighbors(0, 0, 1) == [0]

dynamic = RBush().load(items)
dynamic.insert((5, 5)).remove(items[0])
assert dynamic.search((3, 3)) == [items[1]]
```

Both indexes accept points, bounding boxes, geometries and features. They store 2D bounds at insertion time. Touching boxes intersect. Neighbors are ordered by distance to the box, then by insertion order. Apply a geometry predicate to filter candidates when you need exact matches.

- `Flatbush` returns zero-based insertion indices. Pass an N×2 or N×4 float64 array to `load`, `add_all` or `search_batch` for direct coordinate access. For window `i`, the batch result is `ids[offsets[i]:offsets[i + 1]]`. Both arrays use NumPy's `intp` dtype.
- For incremental construction, reserve capacity, call `add` or `add_all`, call `trim()` if space remains, and finish with `finish()`. Flatbush v3 Float64 reads preserve leaf order and rebuild parent nodes from validated bounds. Rebuild after changing geometries. See [index performance and interoperability](docs/spatial-indexes.md).
- `RBush` keeps the original objects. Remove an item before changing its geometry and reinsert it afterwards. Internally it combines packed R-trees, filters deleted entries and periodically rebuilds. Tree shape and traversal order can differ from JavaScript. `to_json()` returns a tree dictionary for `from_json()`. For JSON exchange with JavaScript, use serializable items with `minX`, `minY`, `maxX` and `maxY`.

## Development

See [the architecture guide](docs/architecture.md) for the module map, data ownership and the path from a batch call to a native geometry operation.

Use uv, CMake and a C++17 compiler. The source distribution includes the Boost.Geometry headers and fast_float for WKT and JSON number parsing. [Dependency notes](docs/dependencies.md) list the upstream revisions, licenses and update procedures. Builds use the vendored sources.

| Command | Purpose |
| --- | --- |
| `make lint_install` | Install the Git hook on first setup |
| `make build` | Install an editable package in `.venv` |
| `make test` | Run the Python tests, including interoperability tests when their optional packages are present |
| `make test_reuse_geojson` | Build the [standalone nanobind example](reuse_geojson/) from its source distribution and test it against this checkout |
| `make lint` or `make format` | Run pre-commit across the repository. Review automatic changes and rerun if it edits files |
| `make benchmark` | Run the geometry and spatial query benchmarks locally |
| `make benchmark_spatial` | Measure Geobuf indexes and compare rectangle trees with geoindex-rs and rstar-python |
| `make benchmark_docs` | Run the comparison suites and regenerate the [benchmark reports](docs/benchmarks.md) |
| `make benchmark_docs_check` | Check the reports against saved measurements without timing anything |
| `make wasm` | Build the C++17 module with Emscripten and track its header dependencies |
| `make npm-test` | Build and test the npm package locally |
| `make npm-benchmark` | Run the WASM point-in-polygon benchmark |
| `make npm-pack` | Pack and install-test the npm tarball |
| `make release_to_npm` | Dispatch the trusted-publisher npm workflow on `main` |
| `make package` | Build the source distribution and wheel in `dist/` and check both generated stub files |
| `make install` | Build a fresh wheel for `.venv` and install it directly, even when `dist/` contains older releases |

For C++, add `src/notshapely/include` to your include path. Start with `api.hpp`, `polyline.hpp` or `geobuf/index.hpp` and the [native example](tests/native.cpp). See [development guidelines](AGENTS.md) for reference repositories and implementation conventions.

For GeoJSON data and serialization alone, include `<geojson_io.hpp>` and `<geobuf/geobuf.hpp>`. Run `make -C reuse_geojson package` to build the [standalone example](reuse_geojson/README.md). Its source archive and wheel include the C++17 headers for JSON, MessagePack and Geobuf without Boost or Eigen.

### Type hints and continuous integration

During installation nanobind generates `notshapely/_core/__init__.pyi` and `notshapely/_core/extras.pyi`. Both ship with `py.typed`. GitHub Actions checks formatting, installation and tests across Linux, macOS and Windows on pull requests and pushes to `main`. Running the Wheels workflow manually or pushing a tag starting with `v` builds distribution artifacts. Publishing requires an explicit workflow input.

### Pyodide and WebAssembly

The direct npm build uses `em++` and Node.js. Run `make npm-test` to build both
module files and run the JavaScript and Python regression tests. CMake users
can run `emcmake cmake -S . -B build/wasm -DNOTSHAPELY_BUILD_WASM=ON -DCMAKE_BUILD_TYPE=Release`
and `cmake --build build/wasm` for the same C++ entry point. Both builds enable
exception handling so JavaScript callers can catch invalid inputs.

`make pyodide_wheel` uses uv and the Pyodide cross-compilation toolchain to write a `*wasm32.whl` to `dist/`. The default Python 3.12 build targets Pyodide 0.27.8 and ABI `2024_0`. Select another interpreter with `make pyodide_wheel PYODIDE_PYTHON=3.13`. The SDK's Node.js runs the target interpreter to generate the type stubs.

Use a Pyodide runtime matching the wheel. This example assumes the page has loaded Pyodide 0.27.8 and serves `dist/` from the same HTTP origin.

```js
const pyodide = await loadPyodide();
await pyodide.loadPackage("numpy");
await pyodide.loadPackage("./dist/notshapely-0.7.1-cp312-cp312-pyemscripten_2024_0_wasm32.whl");
console.log(pyodide.runPython("import notshapely as n; n.box(0, 0, 3, 4).area")); // 12
```

On pull requests the Wheels workflow builds a source distribution and tests the Pyodide wheel with NumPy, spatial indexes, Geobuf, Polyline, coordinate transforms and type stubs. Download `wheels-pyodide` and select the file matching your Python and Pyodide ABI.

### Preparing a release

Update the version in `pyproject.toml`, `npm/package.json` and the Pyodide wheel example together. [Packaging tests](tests/test_package.py) check the installed version against the npm manifest and this example. Run `make package`, `make pyodide_wheel` and `make npm-pack` to inspect the artifacts locally.

### Publishing to npm

Configure an npm Trusted Publisher for `@cubao/notshapely` with repository `cubao/notshapely`, workflow `npm.yml` and environment `npm`. After the release commit is on `main`, run `make release_to_npm`. The workflow rebuilds the WASM module, runs the Node regression and tarball install test, then publishes only after the tested artifact is available.

### Publishing to PyPI

Set up a PyPI Trusted Publisher for `notshapely` using repository `cubao/notshapely`, workflow `wheels.yml` and environment `pypi`. Authenticate with `gh auth login`. Verify the version in `pyproject.toml` and the tests on remote `main` before running the release command from the repository root.

```sh
make release_to_pypi
```

This submits the [Wheels workflow](https://github.com/cubao/notshapely/actions/workflows/wheels.yml) on remote `main` with `publish=true` through the [GitHub CLI](https://cli.github.com/manual/gh_workflow_run). CI builds and checks the source distribution, native wheels and Pyodide wheels before upload. Local changes must be pushed and merged first. Check progress with `gh run list --workflow wheels.yml --branch main --limit 1`.

To add missing manylinux2014 wheels for an existing release, run `make release_to_pypi MANYLINUX2014_ONLY=true`. CI still checks the source distribution and uploads only the requested wheels. PyPI files with existing names are skipped. Increase the version when the package changes.

Linux x86-64 builds for CPython 3.9–3.13 include manylinux2014 wheels for glibc 2.17 and later. On older systems with a supported Python, use `python -m pip install --only-binary=:all: notshapely` so pip selects a compatible NumPy wheel. The official CPython 3.14 NumPy x86-64 wheels require glibc 2.27 or later.
