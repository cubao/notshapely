# notshapely tutorial and migration guide

This guide shows how to use notshapely for planar geometry and how to migrate from Shapely or pybind11-geobuf. The Python API uses nanobind to call C++17 code. Mapbox containers hold the data, and Boost.Geometry and native algorithms perform the calculations. The only runtime dependency is NumPy.

## 1. Installation and first steps

Use Python 3.9 or later. Install and run the package with the same interpreter. The last command saves this guide for offline reading.

```sh
python3 -m pip install notshapely
python3 -m notshapely
python3 -m notshapely > tutorial.md
```

Each Python example runs independently. Start by constructing a rectangle from its corners, testing an interior point and a boundary point, and intersecting two regions.

```python
import notshapely as ns

region = ns.Polygon([(0, 0), (4, 0), (4, 3), (0, 3)])
assert region.area == ns.area(region) == 12
assert region.contains(ns.Point(1, 1))
edge = ns.Point(0, 1)
assert not region.contains(edge) and region.covers(edge)

part = ns.intersection(region, ns.box(2, 1, 5, 4))
assert part.area == 4
assert ns.from_wkb(part.wkb).equals(part)
```

Planar operations use XY. Distances use the input coordinate units and areas use their squares. Project longitude and latitude before calculating metres or square metres. For small areas, `extras.lla2enu_cheap` provides a local approximation. `set_srid` changes only the identifier. Use `transform` with your own conversion function to change coordinates.

## 2. Migrating from Shapely

These examples use Shapely 2.2.0 as a reference. Start with imports and create independent geometries from the same WKT in each library. Then check arrays, indexes and file formats. Existing Shapely objects can cross the boundary through WKB or the Python geo interface.

| Shapely usage | Equivalent or adjustment in notshapely |
| --- | --- |
| `import shapely as sh` | `import notshapely as sh`. Start with top-level functions |
| `from shapely.geometry import Point, shape, mapping` | `from notshapely.geometry import Point, shape, mapping` |
| `from shapely.strtree import STRtree` | `from notshapely.strtree import STRtree` or `ns.STRtree` |
| `shapely.wkt.loads(text)`, `shapely.wkb.loads(data)` | `ns.from_wkt(text)`, `ns.from_wkb(data)`. Write with `to_wkt` and `to_wkb` |
| `shapely.ops.unary_union(items)` | `ns.union_all(items)` or `ns.unary_union(items)` |
| `line.interpolate(d)`, `line.project(p)` | Keep the methods or use `ns.line_interpolate_point(line, d)` and `ns.line_locate_point(line, p)` |
| `shapely.prepared.prep(g)` | Call `ns.prepare(g)` and keep using `g`. The function returns `None` |
| Immutable geometries as dictionary keys | Geometries are mutable. Use stable IDs as keys and update external indexes after edits |
| `shapely.ops`, `affinity`, `plotting` or GEOS-specific interfaces | Check the top-level functions individually. Use `transform` to edit coordinates. Submodules, aliases, plots and exceptions have partial coverage |
| NumPy ufunc keywords | Many functions broadcast. Check support for `out`, `where`, `indices`, `axis` and `grid_size` on each function with commands such as `help(ns.union_all)` |

The next example requires Shapely. Use `ns.from_wkb(old.wkb)` to import and `sh.from_wkb(new.wkb)` to export. To preserve an SRID, write extended WKB with `include_srid=True`.

```python
import math
import shapely as sh
from shapely.geometry import mapping
import notshapely as ns

text = "LINESTRING (0 0, 3 4, 6 4)"
old, new = sh.from_wkt(text), ns.from_wkt(text)
assert math.isclose(sh.length(old), ns.length(new))
assert ns.from_wkb(old.wkb).equals(new)
assert sh.from_wkb(new.wkb).equals(old)
assert ns.shape(mapping(old)).equals(new)
assert new.interpolate(5).equals(ns.Point(3, 4))
```

Compare geometry types, empty values and topology first. Then compare coordinates and measurements with tolerances appropriate to the data. Ring start positions, winding, component order and the order of equidistant matches can differ. Use `equals` for topology or `equals_exact(a, b, tolerance=1e-8, normalize=True)` for normalized coordinate structure. Check Z, SRID and application properties separately. Equivalent shapes can have different WKT strings.

## 3. Geometries, features and properties

### Constructing geometries from arrays

Use a row of two or three numbers for one point and an N×2 or N×3 array for a sequence. Choose a geometry type explicitly, then pass the geometry and optional properties to `Feature`. Geometry constructors copy coordinates, so the input can be reused or modified immediately.

```python
import numpy as np
import notshapely as ns

arr = np.array([[0, 0, 10], [3, 4, 20], [6, 4, 30]], dtype=float)
start = ns.Point(arr[0])
route = ns.Feature(ns.LineString(arr), {"name": "trail"}).id(42)
assert start.z == 10 and route.length == 8  # Length uses XY.
np.testing.assert_array_equal(route.as_numpy(), arr)
arr[:, 2] += 5
assert route.geometry().coords[0] == (0, 0, 10)
route.set_coordinates(arr)
assert route.geometry().coords[0] == (0, 0, 15)
```

Pass one array for the outer ring and a sequence of arrays for the holes. The rings may have different vertex counts. `Polygon` closes open rings.

```python
import numpy as np
import notshapely as ns

shell = np.array([[0, 0], [6, 0], [6, 4], [0, 4]])
hole = np.array([[1, 1], [1, 3], [3, 3], [3, 1]])
lot = ns.Polygon(shell, holes=[hole])
assert lot.area == 20
assert not lot.contains(ns.Point(2, 2))
lots = ns.FeatureCollection([ns.Feature(lot, {"zone": "A"}).id(7)])
assert lots[0].geometry().equals(lot)
```

Use the lowercase factories for independent geometries. For example, `ns.points(arr)` returns one Point per row and `ns.MultiPoint(arr)` groups the same rows into one geometry. With equal vertex counts, stack the inputs on a new axis. For different counts use a list of geometries or `from_ragged_array`.

```python
import numpy as np
import notshapely as ns

xy = np.array([[0, 0], [3, 0], [3, 4]])
batch = np.stack([xy, xy + [10, 0]])  # (2 paths, 3 vertices, 2 ordinates)
assert ns.points(batch).shape == (2, 3)
lines = ns.linestrings(batch)
np.testing.assert_allclose(ns.length(lines), [7, 7])
np.testing.assert_allclose(ns.area(ns.polygons(batch)), [6, 6])
features = ns.FeatureCollection([ns.Feature(line).id(i) for i, line in enumerate(lines)])
assert features[1].geometry().bounds == (10, 0, 13, 4)
```

### Working with features

A Geometry holds a shape. A Feature adds an ID and ordered properties. A FeatureCollection holds a sequence of features. Geometry operations extract a feature's shape and return results without the original properties. To keep properties, write the result back to the feature or create a new Feature with a copy of the properties.

```python
import notshapely as ns

site = ns.Feature(ns.Point(1, 2, 3), {"name": "Shanghai"}).id(7)
assert site.geometry().x == 1
assert ns.distance(site, ns.Point(1, 2)) == 0

props = site.properties()
props["active"] = True
site.properties(props).geometry(ns.Point(3, 4, 5))
fc = ns.FeatureCollection([site])
assert len(fc) == 1 and fc[0].id() == 7
assert ns.FeatureCollection().from_json(fc.to_json())[0].properties() == props
```

Read an ID with `f.id()` and set it with `f.id(7)`. Setters return the object for chaining. `f.properties()` returns a Python snapshot. Missing or null properties read as `None` until the first write. Use `f.properties(name)` for one value and `f.properties([name1, name2])` for several. Call `f.properties(name, value)` to set a key or `f.properties(name, None)` to delete it. The same key forms work on `custom_properties()`, which excludes reserved GeoJSON members.

`f.geometry()` returns a live `GeometryView`. It follows replacements of the feature's geometry. Edit foreign members through the view and use the feature itself for coordinate changes. Property writes preserve prepared geometry and measurement caches.

Use `_properties_()` or `_custom_properties_()` for a live `ojson` handle. Indexing and `get(key, default)` return handles for existing keys. Call `()` or `.value()` to get a Python snapshot. Assigning `None` through a handle stores JSON null. Use `del` to remove a key.

```python
import notshapely as ns

site = ns.Feature(ns.box(0, 0, 2, 2), {"samples": [1, 2]})
site.geometry().custom_properties("source", "survey")
samples = site._properties_()["samples"]
saved = samples.copy()
samples[-1] = 5
assert site.properties("samples") == [1, 5]
assert saved() == [1, 2]
site.properties({"samples": [7, 8]})
assert samples() == [7, 8]
```

A handle follows its path in the current object, including handles created from `ns.ojson(value)`. If a key disappears or an index goes out of range, reading the handle raises `KeyError` or `IndexError`. Use `.copy()` on a handle, geometry, feature or collection to keep an independent value.

| Data to preserve | Write | Read |
| --- | --- | --- |
| Geometry | `g.wkt`, `g.wkb`, `g.wkb_hex` | `ns.from_wkt(text)`, `ns.from_wkb(data)` |
| Python geo interface dictionary | `ns.mapping(g)` | `ns.shape(obj)` |
| GeoJSON geometry text | `ns.to_geojson(g)` | `ns.from_geojson(text)` |
| Google Polyline | `ns.to_polyline(g, precision=5)` | `ns.from_polyline(text, precision=5)` |
| Full object including ID and properties | `f.to_dict()`, `f.to_json()` | `ns.GeoJSON(d)`, `ns.Feature().from_json(text)` |
| MessagePack or Geobuf bytes | `fc.to_msgpack()`, `fc.to_geobuf()` | `ns.FeatureCollection().from_msgpack(data)`, `ns.FeatureCollection().from_geobuf(data)` |

**Use the object's serialization methods to retain properties.** `ns.to_geojson(feature)`, `ns.mapping(feature)` and WKT/WKB export the shape alone. Use `ns.GeoJSON()` when the incoming type is unknown. `obj.dump(path)` and `ns.GeoJSON().load(path)` select the format from `.json`, `.geojson`, `.mpk`, `.msgpack`, `.pbf` or `.geobuf`.

### Google Polyline

Encode a Point, a LineString or a Feature containing one of them. Pass coordinates as X, Y. The standard 2D string stores Y, X deltas. For geographic data X is longitude and Y is latitude. The codec leaves the CRS and geographic ranges up to the caller. Both empty points and empty lines encode to an empty string. Decoding returns an empty LineString for an empty string, a Point for one coordinate and a LineString otherwise.

```python
import notshapely as ns

line = ns.LineString([(-120.2, 38.5), (-120.95, 40.7), (-126.453, 43.252)])
encoded = ns.to_polyline(line)
assert encoded == "_p~iF~ps|U_ulLnnqC_mqNvxq`@"
assert ns.from_polyline(encoded).coordinates() == line.coordinates()

route = ns.Feature(ns.LineString([(121.473701, 31.230401, 4.25), (121.474, 31.231, -2.5)]))
options = dict(precision=6, z_precision=2)
text = route.to_polyline(**options)
assert ns.from_polyline(text, **options).coordinates() == route.geometry().coordinates()
```

- `precision` sets the number of XY decimal places and defaults to 5. The default encoding omits Z. Supplying `z_precision` requires Z on every nonempty input and writes Y, X, Z deltas with the original Z units. This is a notshapely extension. Use 2D mode for Google or gometry interoperability.
- Both precisions accept integers from 0 to 11. The codec scales by the corresponding power of ten, rounds to the nearest integer and resolves ties toward positive infinity. At precision 0, −0.5 becomes 0 and 0.5 becomes 1. Quantization loses detail. Adjacent quantized values can become indistinguishable beyond the range of consecutive integers representable in double precision.
- The string omits version, dimension and precision. Use the same arguments for decoding. Mismatched arguments can still produce plausible coordinates. Encoding rejects non-finite inputs and scaled values or deltas outside int64. Invalid characters, truncated or oversized groups and accumulated overflow raise `ValueError`.

## 4. Coordinates, arrays and batch operations

```python
import numpy as np
import notshapely as ns

sites = ns.points([0, 1, 3], [0, 1, 2])
region = ns.box(0, 0, 2, 2)
assert ns.contains(region, sites).tolist() == [False, True, False]
xy = ns.get_coordinates(sites)
assert ns.intersects_xy(region, xy).tolist() == [True, True, False]
assert ns.contains_xy(region, xy[:, 0], xy[:, 1]).sum() == 1

regions = np.array([region, ns.box(2, 1, 4, 3)], dtype=object)
inside = ns.contains_xy(regions[:, None], xy)
assert inside.tolist() == [[False, True, False], [False, False, True]]

line = ns.LineString([(0, 0), (3, 4)])
xyz = line.as_numpy()
assert xyz.shape == (2, 3) and not xyz.flags.writeable
shifted = ns.transform(line, lambda a: a + np.array([10, 0]))
assert shifted.bounds == (10, 0, 13, 4)
kind, coords, offsets = ns.to_ragged_array([line, shifted])
assert ns.from_ragged_array(kind, coords, offsets)[1].equals(shifted)
```

- `as_numpy()` returns a read-only N×3 float64 snapshot. It fills missing Z with zero and flattens compound geometries in order. Use `.copy()` for a writable array or ragged array offsets to preserve part and ring boundaries.
- `get_coordinates` returns N×2 by default. With `include_z=True`, missing Z becomes NaN. Use `return_index=True` to trace each coordinate to its source. Pass `include_z=True` to `ns.transform` to retain XYZ coordinates while keeping XY parts two-dimensional. For a FeatureCollection, `ns.transform` applies the callback to all rows together and returns a copy with the original IDs and properties.
- Use `ns.transform_coordseq` to change the number of rows in a line or ring. The callback runs separately for each point, line and ring with coordinates. A point must keep one row. A nonempty line needs at least two rows. Rings close automatically in XY and need at least four rows after closure. With `include_z=True`, the callback can supply heights for a 2D geometry. If every height is NaN, a nonempty geometry stays 2D.
- Both functions copy the inputs before calling Python, including live geometry views. With `include_z=None`, `ns.transform` calls the function once for XYZ inputs and once for XY inputs. Either group can be empty. `ns.transform_coordseq` infers the dimension of each input separately and constructs the result from the returned rows.
- The top-level `set_coordinates` returns a new object for a single geometry. It may replace elements in a NumPy object array, so copy the array first if needed. Geometry, Feature and FeatureCollection methods `obj.set_coordinates(xy_or_xyz)` update the object in snapshot order. Match the number of rows, including closing ring vertices. A closed ring must remain closed in XY. Its two endpoint heights may differ. A closure error leaves the input and its caches intact.
- For polygons, `contains_xy` excludes the boundary and `intersects_xy` includes it. Both accept separate X and Y inputs or an array of shape `(..., 2)`. NumPy broadcasts the geometry array against the coordinate dimensions before the last axis. A missing geometry yields `False`. Repeated queries reuse cached edges. Call `prepare` to warm caches, `is_prepared` to inspect them and `destroy_prepared` to clear them. The implementation differs from GEOS.
- `None` is missing and `ns.Point()` is empty. Check them with `is_missing` and `is_empty` respectively. Reading coordinates from an empty point raises `ValueError`. Invalid WKT or WKB raises by default. Pass `on_invalid="ignore"` to get `None`.

For example, keep the first and last points of each route while preserving the feature metadata.

```python
import notshapely as ns

routes = ns.MultiLineString([[[1, 1], [1, 2], [2, 3]], [[4, 5], [6, 7]]])
feature = ns.Feature(routes, {"route": "east"}).id(9)
ends = ns.transform_coordseq(feature, lambda rows: rows[[0, -1]])
assert ends.geometry().coordinates() == [[[1, 1], [2, 3]], [[4, 5], [6, 7]]]
assert ends.id() == 9 and ends.properties() == {"route": "east"}
assert len(feature.as_numpy()) == 5
```

### Reducing an axis

`union_all`, `intersection_all` and `symmetric_difference_all` combine all inputs into one geometry by default. Set `axis` to combine each row or column independently. The output keeps the other axes in order. Missing values are skipped. An empty row or a row containing only `None` produces an empty GeometryCollection.

```python
import notshapely as ns

a, b = ns.box(0, 0, 2, 2), ns.box(1, 1, 3, 3)
groups = [[a, b], [a, None], [None, None]]
by_row = ns.union_all(groups, axis=-1)
assert ns.area(by_row).tolist() == [7, 4, 0]
assert ns.area(ns.union_all(groups, axis=0)).tolist() == [4, 4]
assert ns.union_all(groups).area == 7
```

### Ragged coordinate arrays

Use `to_ragged_array` to keep part boundaries while working with a flat coordinate matrix. The returned tuple contains the geometry type, a contiguous float64 array and integer offsets ordered from inner to outer. A LineString needs one offset array. A Polygon uses two arrays, one for rings and one for polygons. A MultiPolygon adds a third for the groups of polygons. A Point has no offsets.

```python
import notshapely as ns

routes = ns.from_wkt(["LINESTRING (0 0, 1 1)", "LINESTRING EMPTY",
                      "LINESTRING (2 2, 3 3, 4 4)"])
kind, coords, (offsets,) = ns.to_ragged_array(routes)
assert offsets.tolist() == [0, 2, 2, 5]
tail = ns.from_ragged_array(kind, coords, (offsets[1:],))
assert tail[0].is_empty and tail[1].equals(routes[2])
```

To decode a range, slice only the outermost offsets. Keep both endpoints for each range and supply the original coordinate and inner offset arrays. Offsets must be nonnegative, nondecreasing integers within the corresponding buffer. Decoded geometries own their coordinates. Missing inputs round-trip as empty geometries, and empty Points occupy NaN rows. A mix of singular and multipart shapes of one family uses the multipart type. GeometryCollection and LinearRing inputs are unsupported.

### Interpolation and projection

Pass an array of distances to sample a route. Project the resulting points back to distances along the line. Set `normalized=True` to work in fractions of total length. Negative distances count from the end.

```python
import numpy as np
import notshapely as ns

arr = np.array([[0, 0], [3, 4], [6, 4]])
route = ns.Feature(ns.LineString(arr), {"name": "trail"})
samples = route.interpolate([0, 5, -1])
np.testing.assert_allclose(ns.get_coordinates(samples), [[0, 0], [3, 4], [5, 4]])
offsets = np.empty(3)
ns.line_locate_point(route, samples, out=offsets)
np.testing.assert_allclose(offsets, [0, 5, 7])

routes = ns.linestrings(np.stack([arr, arr + [10, 0]]))
result = ns.line_interpolate_point(routes[:, None], [0, 0.5, 1], normalized=True)
assert result.shape == (2, 3)
```

Both operations broadcast over arrays and accept a NumPy `out` array. Use object dtype for points and float64 for distances. For missing inputs interpolation returns `None` and projection returns NaN. `segmentize`, `simplify` and `remove_repeated_points` also broadcast numeric parameters across geometries. To subdivide by XY distance on a geometry use `segmentize`. For XYZ distances on a coordinate array use `extras.densify_polyline`.

### Local coordinates and GCJ-02

The four functions below in `notshapely.extras` accept a vector or an array of shape `(..., 2)` or `(..., 3)` in XY or XYZ order. They return a new float64 array of the same shape. With a Geometry, Feature or FeatureCollection, functions return a transformed copy and methods modify the object and return `self`.

```python
import numpy as np
import notshapely as ns
from notshapely import extras as tf

route = ns.LineString([[121.5, 31.2, 14.2], [121.505, 31.223, 84.5]])
anchor = route.as_numpy()[0]
fc = ns.FeatureCollection([ns.Feature(route, {"name": "A"}).id(7)])
local = tf.lla2enu_cheap(fc)
np.testing.assert_allclose(local.as_numpy()[1], [476.52178564, 2550.07688581, 70.3])
assert local.enu2lla_cheap(anchor_lla=anchor) is local
np.testing.assert_allclose(local.as_numpy(), fc.as_numpy())
assert local[0].id() == 7 and local[0].properties() == {"name": "A"}

lng, lat = tf.wgs84_to_gcj02(121.473701, 31.230401)
np.testing.assert_allclose(tf.gcj02_to_wgs84(lng, lat), [121.473701, 31.230401],
                           rtol=0, atol=1e-10)
gcj = tf.wgs84_to_gcj02(route)
np.testing.assert_array_equal(gcj.as_numpy()[:, 2], route.as_numpy()[:, 2])
np.testing.assert_allclose(gcj.gcj02_to_wgs84().as_numpy(), route.as_numpy(),
                           rtol=0, atol=1e-10)
```

- `lla2enu_cheap(llas, anchor_lla=None)` converts longitude and latitude differences in degrees to east and north distances in metres using fixed scales at the anchor latitude. Pass longitude first. Heights are subtracted in metres. Without an explicit anchor, the first nonempty coordinate applies to the entire call, even across features. Use the same explicit anchor across batches.
- `enu2lla_cheap(enus, anchor_lla)` reverses the conversion using the same anchor. Supply a nonempty Point or a two- or three-component vector. Missing anchor height defaults to zero. Two-dimensional inputs stay two-dimensional. This local approximation ignores changes in curvature and does not wrap across the antimeridian. Anchor latitude must lie strictly between the poles.
- `wgs84_to_gcj02` and `gcj02_to_wgs84` also accept separate `lng, lat` arguments and return a pair. They preserve Z and apply the approximation to **every point without a regional filter**. The inverse uses iteration. Round-trip error measures numerical consistency of the formula. The model is undefined at the poles, and the inverse can have multiple solutions near them.
- Transformations retain geometry structure, component dimensions, IDs, properties and foreign members. Update SRIDs, coordinates stored in properties and user-provided `bbox` values separately. New coordinates invalidate internal geometry caches. Existing snapshots and indexes keep the old data. Non-finite values, invalid anchors and failure to converge raise `ValueError` and leave the object unchanged.

### Point hulls and polyline densification

The array functions in `notshapely.extras` work on rows of coordinates. The Shapely-style `ns.convex_hull(geometry)` and `ns.concave_hull(geometry, ratio=...)` continue to return geometries.

```python
import numpy as np
from notshapely import extras

points = np.array([[0, 0, 7], [3, 0, 1], [3, 3, 5], [0, 3, 3], [1, 0.2, 9]])
outer = extras.convex_hull_indexes(points)
inner = extras.concave_hull_indexes(points, convex_hull_indexes=outer)
np.testing.assert_array_equal(extras.concave_hull(points), points[inner])
line = extras.densify_polyline([[0, 0, 0], [3, 4, 12]], max_gap=3)
assert len(line) == 6
```

- `convex_hull` and `concave_hull` use XY to select rows, retaining extra columns and the input NumPy dtype. Lists and tuples give a list of original rows. The `_indexes` variants return a one-dimensional int32 array. The boundary omits the repeated closing vertex. A single unique XY gives one row and a collinear cloud gives its endpoints by default.
- `convex_hull` starts at the smallest (X, Y) pair and proceeds clockwise. Use `include_colinear=True` to retain points along edges or `order_only=True` to sort all rows clockwise around the lowest (Y, X) point.
- `concave_hull` refines convex edges using Concaveman. Lower `concavity` values add detail (default 2). Infinity keeps the convex hull. Edges shorter than `length_threshold` stop subdividing (default 0). For longitude and latitude use `is_wgs84=True` to measure in metres with the first point as the local origin. The output retains the original coordinates. `wgs84_to_east_north` returns the projected XY coordinates.
- `densify_polyline(polyline, max_gap)` divides each segment into equal parts using Euclidean distance in all two or three columns. It collapses consecutive identical points. A nonpositive gap returns an unchanged float64 copy.

### 3D coordinate frames

Pass N×3 arrays to `lla2ecef`, `ecef2lla`, `lla2enu`, `enu2lla`, `ecef2enu` and `enu2ecef`. LLA rows hold longitude and latitude in degrees followed by ellipsoidal height in metres. ECEF and ENU use metres. The first two functions also take three separate numbers and return one vector.

```python
import numpy as np
from notshapely import extras as tf

lla = np.array([[121.5, 31.2, 14.2], [121.505, 31.223, 84.5]])
enu = tf.lla2enu(lla, cheap_ruler=False)
xyz = tf.enu2ecef(enu, anchor_lla=lla[0])
np.testing.assert_allclose(tf.ecef2lla(xyz), lla, rtol=0, atol=1e-8)
T = tf.T_ecef_enu(lla[0])
tf.apply_transform_inplace(T, enu)
np.testing.assert_allclose(enu, xyz, rtol=0, atol=1e-8)
```

The first input point sets the origin when converting to ENU unless you pass `anchor_lla=`. Converting from ENU requires the same anchor. LLA ↔ ENU defaults to fixed scales from `cheap_ruler_k(latitude)`. Pass `cheap_ruler=False` for a 3D tangent frame through ECEF. ECEF ↔ ENU uses the tangent frame by default.

`R_ecef_enu(lon, lat)` rotates ENU vectors into ECEF. `T_ecef_enu(lon, lat, alt)` adds the anchor translation. `apply_transform(T, coords)` returns a new array. The in-place version requires a writable, aligned, C-contiguous float64 array and a positive `batch_size` (default 1000).

## 5. Choosing a spatial index

| Index | Use case | Query result |
| --- | --- | --- |
| `STRtree` | Fixed geometry collection, predicates and nearest geometry | Original input indices |
| `extras.Flatbush` | Bulk loading and saving a static bounding box index | Insertion indices |
| `extras.RBush` | Dynamic insertion and removal | Original objects |
| `GeobufIndex` | Read encoded features by bounds, index or ID | Set of candidate indices with on-demand decoding |

```python
import notshapely as ns
from notshapely.extras import Flatbush, RBush

points = [ns.Point(1, 1), ns.Point(3, 3)]
region = ns.box(0, 0, 2, 2)
tree = ns.STRtree(points)
assert tree.query(region, predicate="contains").tolist() == [0]
assert tree.nearest(ns.Point(3.1, 3)) == 1

fixed = Flatbush.load(points)
assert Flatbush.from_bytes(fixed.data).search(region.bounds) == [0]
ids, offsets = fixed.search_batch([region, (2, 2), (3, 3)])
assert offsets.tolist() == [0, 1, 1, 2]
assert ids[offsets[2]:offsets[3]].tolist() == [1]
dynamic = RBush().load(points)
dynamic.remove(points[0]).insert((5, 5))
assert not dynamic.collides(region.bounds)
```

An STRtree queries a snapshot taken at construction. The predicate applies to the query geometry first and the indexed geometry second. In the example, the region contains the indexed point. Rebuild the tree after editing geometries.

- `query` and `query_nearest` skip missing and empty inputs. For a batch they return two rows of indices for the query inputs and indexed items respectively. Matches are grouped by query position and ordered by tree input position. Use `query_nearest(return_distance=True)` for a distance per match, including ties by default.
- For `query(..., predicate="dwithin", distance=r)`, use a scalar radius for one geometry. For a batch, supply a scalar or an array that broadcasts to the query shape. Negative and NaN radii yield no matches.
- `nearest` returns a single index per input, preserves array shape and rejects missing or empty probes on a nonempty tree. On an empty tree it returns `None`.

Flatbush and RBush accept points, boxes, geometries and features. `search` and `collides` include boundary contact. `neighbors` orders results by distance from a point to each box. Apply a predicate to test the underlying geometries. Flatbush supports `add`, `add_all` and `finish`. Call `trim()` before finishing if you have unused capacity. Its binary format supports Flatbush v3 Float64. With RBush, remove an object before editing and insert it again afterwards. `to_json()` and `from_json()` exchange tree dictionaries. Supply serializable leaf objects for JSON storage.

Use `Flatbush.search_batch(windows)` to query many windows at once. You can pass an N×2 float64 array of points or an N×4 array of boxes in min X, min Y, max X, max Y order. The two NumPy `intp` arrays store the matching IDs and the offsets of each window's slice. Equal consecutive offsets indicate no matches. Each slice has the same order as `search` on that window. Results remain valid after the tree is released.

## 6. Geobuf precision and random access

```python
import notshapely as ns

fc = ns.FeatureCollection([
    ns.Feature(ns.Point(1.12345678, 2, 3.456), {"name": "A"}).id(7),
    ns.Feature(ns.Point(8, 9, 1), {"name": "B"}).id(8),
])
data = fc.to_geobuf(precision=7, round_z=2)
idx = ns.GeobufIndex.indexing(data)
index = ns.GeobufIndex()
index.init(idx, data)
hits = index.query([0, 0], [3, 3])
assert hits == {0}
assert index.decode_features(sorted(hits))[0].geometry().z == 3.46
assert index.decode_feature_of_id("7").properties("name") == "A"
```

- `to_geobuf` and `dump` support `precision=8`, `only_xy=False` and `round_z=None`. Precision caps decimal places from 0 to 18. Very large scaled coordinates can overflow. `only_xy` drops Z. `round_z` rounds Z separately. A payload has one dimension, so mixed inputs can introduce zero padding. Geobuf has no standalone LinearRing type.
- For pybind11-geobuf interoperability, `Encoder(max_precision=10**6).encode(obj)` takes a decimal scale factor and defaults to at most six decimal places. `Decoder().decode(data)` returns a notshapely object. Check precision, Z and property order when comparing decoded values. Encoded bytes may differ.
- `indexing_bytes(data)` and `indexing(data)` return bytes. Use `init(idx)` for candidate searches. For `decode_feature(i)` or lookup by string ID, pass matching data with `init(idx, data)`, which stores a copy. Rebuild the index after encoding new data.
- Indexes written before 0.5.0 remain readable. A new index groups nearby feature bounds using Hilbert order. Rebuilding the `.idx` file leaves a matching `.pbf` file and its feature numbers unchanged. Features without bounds remain accessible by row or ID.
- For large files, build with `ns.GeobufIndex.indexing("sites.pbf", "sites.idx")`, then map with `index.mmap_init("sites.idx", "sites.pbf")`. The two methods take file paths in opposite order. Build to a different file from the source. Keep the data file unchanged while it is mapped. A failed load leaves the previous index and data usable.

## 7. Migrating from pybind11-geobuf

Here `gb` refers to pybind11-geobuf 0.2.6 and `ns` to notshapely. Both support chaining setters, Geobuf bytes, file indexes and lookup by ID. Exchange bytes or Python dictionaries between the two extensions. Each extension has its own C++ object types.

| pybind11-geobuf | Equivalent or adjustment in notshapely |
| --- | --- |
| `gb.geojson.Feature()`, `gb.geojson.FeatureCollection()` | `ns.Feature()`, `ns.FeatureCollection()`. `Feature.geometry()` returns a live `GeometryView`; its custom properties are mutable, while coordinates and transforms remain read-only |
| `gb.geojson.GeoJSON().from_rapidjson(gb.rapidjson(d))` | `ns.GeoJSON(d)` for dictionaries or `ns.GeoJSON().from_json(text)` for JSON. jsoncons preserves property order |
| `obj.to_rapidjson()` | Use `obj.to_dict()`, `obj.to_json()` or `obj.to_msgpack()` directly |
| `obj.to_geobuf(precision=8, only_xy=False, round_z=None)` | Keep these keywords. Both standalone encoders take a scale factor. Pass `Encoder(max_precision=10**8)` explicitly for eight decimal places |
| `gb.Decoder().decode(data)` returns JSON text | `ns.Decoder().decode(data)` and `decode_to_geojson(data)` return objects. Call `.to_json()` for text or `ns.Feature().from_geobuf(data)` for a known type |
| Writable `as_numpy()` views and `to_numpy()` copies | `as_numpy()` returns a read-only snapshot. Use `.copy()` for editing and `set_coordinates` to write back |
| `fc.append(f)`, `fc.extend(items)` | Construct `ns.FeatureCollection(items)` or edit the list returned by `fc.features()` and call `fc.features(items)` |
| `feature.bbox()`, translation and scaling methods | Read `feature.bounds`. Use `feature.affine(T)` with a 4×4 matrix or `feature.transform(fn)` on three-component vectors. Both update the object and preserve properties |
| `obj.custom_properties()` | Read a copy of foreign members. Use `key`, a key sequence, or `key, value` to read, set, or delete one or more members. `_custom_properties_()` returns a live filtered `ojson` view. Feature `_properties_()` is the corresponding live view for standard properties |
| `gb.GeobufIndex.indexing(src, dst)`, `mmap_init(idx, src)` | Keep the file argument order. For memory use `idx = ns.GeobufIndex.indexing(data)` and `init(idx, data)` |
| Custom `feature_id` and `packed_rtree` options, `decode_header`, `decode_non_features` and projection utilities | Coverage varies. The index uses the feature ID first, then properties `id`, `feature_id` and `fid`. For another key, set `f.id(value)` explicitly |

Only this example requires the optional `pybind11-geobuf` package. It transfers data in both directions.

```python
import json
import pybind11_geobuf as gb
import notshapely as ns

old = gb.geojson.GeoJSON().from_rapidjson(
    gb.rapidjson({"type": "Point", "coordinates": [1.25, 2.5, 3]})
)
point = ns.Point().from_geobuf(old.to_geobuf(precision=7))
assert point.z == 3
wire = point.to_geobuf(precision=7)
assert json.loads(gb.Decoder().decode(wire)) == point.to_dict()
```

Check samples of geometries, features and collections separately. Keep the original coordinates to verify negative rounding, zero padding for 2D data, numeric or string IDs, nested properties and index hits. Use an existing index only with the data from which it was built.

## 8. API by task

Import these names from `notshapely`. An object attribute such as `g.area` corresponds to `ns.area(g)`. Binary set operations also support `&`, `|`, `-` and `^`.

| Task | Entry points |
| --- | --- |
| Create geometry | Point, LineString, LinearRing, Polygon, MultiPoint, MultiLineString, MultiPolygon, GeometryCollection, box |
| Geometry formats | from_wkt, to_wkt, from_wkb, to_wkb, from_geojson, to_geojson, from_polyline, to_polyline |
| Bulk construction | points, linestrings, linearrings, polygons, multipoints, multilinestrings, multipolygons, geometrycollections, empty |
| Types and dimensions | GeometryType, geom_type, get_type_id, get_dimensions, get_coordinate_dimension, is_geometry, is_valid_input, has_z, has_m, get_x, get_y, get_z, get_m |
| Components | get_geometry, get_num_geometries, get_parts, extract_unique_points, get_point, get_num_points, get_segments, get_rings, get_exterior_ring, get_interior_ring, get_num_interior_rings, get_num_coordinates, count_coordinates |
| Measurements and positions | area, length, bounds, total_bounds, distance, centroid, point_on_surface, shortest_line, hausdorff_distance, frechet_distance |
| Spatial relations | contains, contains_properly, within, covers, covered_by, intersects, disjoint, touches, crosses, overlaps, dwithin, relate, relate_pattern, equals, equals_exact, equals_identical |
| Validation and repair | is_valid, is_valid_reason, make_valid, is_simple, is_ring, is_closed, is_ccw, remove_repeated_points |
| Set operations and reductions | intersection, union, difference, symmetric_difference, intersection_all, union_all, unary_union, symmetric_difference_all, disjoint_subset_union, disjoint_subset_union_all |
| Boundaries and construction | boundary, envelope, convex_hull, concave_hull, buffer, BufferCapStyle, BufferJoinStyle, clip_by_rect, simplify, snap, segmentize |
| Enclosures, width and clearance | oriented_envelope, minimum_rotated_rectangle, minimum_bounding_circle, minimum_bounding_radius, maximum_inscribed_circle, minimum_width, minimum_clearance, minimum_clearance_line |
| Orientation, precision and coordinates | reverse, normalize, orient_polygons, force_2d, force_3d, transform, transform_coordseq, get_precision, set_precision, get_srid, set_srid |
| Linear referencing and linework | line_interpolate_point, line_locate_point, line_merge, offset_curve, shared_paths, node, split, polygonize, polygonize_full, build_area |
| Triangulation and coverage | delaunay_triangles, constrained_delaunay_triangles, voronoi_polygons, coverage_is_valid, coverage_invalid_edges, coverage_clean, coverage_simplify, coverage_union, coverage_union_all |
| Batch control | setup_signal_checks sets the interval for checking Python signals in batch loops |

## 9. Before deploying

1. **Dimensions and formats.** XY and XYZ are supported. Results can retain Z differently from GEOS. There is no M or XYZM storage. Check non-finite coordinates and EMPTY components of multipart geometries. Convert historical pickles to WKB or GeoJSON in their original environment.
2. **Numerics and topology.** Test nearly collinear or cocircular points, nested rings, narrow gaps and invalid geometries on real inputs. Repair, coverage cleaning, simplification and triangulation can differ. A constrained triangulation can raise an error if it cannot recover an edge.
3. **Arrays and errors.** Check output types, shapes, missing values, defaults and exception handling. Line interpolation and projection accept arrays. Some serializers and constructors take only scalars. The installed type stubs expose signatures to editors.
4. **Scale.** Noding, Voronoi construction, coverage checks and minimum clearance may require pairwise comparisons. Time representative inputs before choosing indexes, batch point queries or partitioning the data.
