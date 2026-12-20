# Paired planar geometry measurements

The [paired CSV](gometry-optimization.csv) compares `0704595` with `9a1bc6d`. It includes the process medians for both builds, the aggregate times in microseconds and the ratio `before_us / after_us`. The [initial comparison](gometry-comparison.md) used a different suite. The [0.3.0 comparison](gometry-0.3.0.md) adds fast_float and Polyline.

## Method

Both builds ran the same extended comparison script on an Apple M3 with macOS 27.0.1 arm64, CPython 3.12.10, NumPy 2.5.5, gometry 4.0.0 and Shapely 2.2.0. The script alternated the starting build across three pairs of processes. Each process measured seven rounds. Each reported time is the median of the three process medians. Reference library values come from processes running the later build. Memory measurements used [separate processes](history/peak-memory.csv).

Fresh calls exclude WKB reconstruction. Second projections exclude the first projection. Repeated calls reuse objects and include disposal of results. The measurements use planar XY coordinates without a CRS transformation. For a new paired comparison, follow the [current instructions](benchmarks.md#comparing-two-builds).

## Implementation at this revision

The planar code used the Mapbox containers, Boost.Geometry and nanobind. The gometry implementation in `../pkgs/gometry` was an algorithm reference. This revision added no Rust sources or runtime dependencies.

### Point arrays and STRtree

notshapely retained NumPy object arrays and read numeric buffers directly, converting to aligned contiguous float64 when necessary. Batch operations read geometries from object arrays and wrote into numeric arrays. Objects with standard fields deferred allocating ordered JSON templates. Existing GeoJSON retained its field order. C++ callers could obtain the template from `Node::materialized_fields()` and the full object from `Node::value()`.

For an index of finite, nonempty points, a closed axis-aligned rectangle without holes can use bounds for `intersects` and `covers`. Rotated rectangles, holes, mixed geometries and boundary-sensitive `contains` need further checks. Dense matches used a bitmap to restore input order and sparse matches used sorting. Results went directly into NumPy `intp` arrays, preserving distinct positions for duplicate inputs.

### Linear referencing

The implementation used cumulative lengths and spatial pruning, with `geometry/line_index.rs` and `line_index/locate.rs` in gometry as references. Long lines and rings built a prefix table for binary search during interpolation. The first projection scanned segments and recorded total length. The next projection could build an R-tree over consecutive blocks of 16 edges. Short and multipart lines used a scan.

When more than half of the block boxes covered the center of the line's bounds, the algorithm retained a scan for overlapping blocks. Ties preferred the smaller offset along the line. Empty projections returned NaN and normalized projection on a nonempty zero-length line returned zero. Coordinate setters replaced nodes, preserving earlier snapshots.

### Measurements, overlays and I/O

- Area, length, bounds and empty checks read native coordinates. Polygon area accumulated relative to the first vertex and subtracted absolute hole areas from the absolute exterior area.
- Polygon unions and differences used Boost. Symmetric difference used union minus intersection with consistent operand order. General intersection retained lines and points for touching inputs.
- WKB parsing checked byte counts before allocation. Native byte order allowed bulk copies. WKT read and wrote numbers directly with a fixed C numeric locale for older macOS deployment targets.
- The jsoncons event reader could fill Mapbox containers directly on large lines, polygons and multipart inputs with leading `type` and `coordinates` fields. Other layouts, features and collections used the ordered JSON reader.

## Regression coverage

The differential tests cover non-contiguous, read-only, non-native-endian and empty NumPy arrays, mixed geometry and missing-value broadcasting, index snapshots and boundaries, line cache invalidation, return trips, zero length, polygon holes and multiple intersections, WKB byte order, truncation and ordered GeoJSON properties. Numeric point arrays of shape `(0, 2)` produce an empty object array. Shape `(N, 0)` produces N empty points.

Additional local checks used fixed seeds for projection and interpolation on walks and return trips (8433), polygon validity after overlays (31203 and 7) and XY/XYZ interchange in multiple formats (59). These samples were specific to this revision.
