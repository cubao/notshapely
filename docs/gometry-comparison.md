# Initial planar geometry comparison

The [original CSV](gometry-results.csv) records notshapely 0.2.0 (`6f564ea`), gometry 4.0.0, Shapely 2.2.0 and polyline-rs 3.0.2. See [paired planar measurements](gometry-optimization.md), [0.3.0 measurements](gometry-0.3.0.md) and the [current report](planar-performance.md) for later runs.

The original run used an Apple M3, macOS arm64, Python 3.12.10 and NumPy 2.5.5. The Rust packages came from released wheels. The source reference at `../pkgs` was `bcc3291a8`. Matching release numbers do not establish that these wheels came from that exact commit.

## Reading the CSV

Each row identifies an operation, size and library. `repeats` counts calls per round. `median_us`, `min_us` and `max_us` summarize time per call over seven rounds. `calls_per_sec` uses the median. Short calls include Python dispatch. The benchmark used fixed random inputs with seed 42, `RAYON_NUM_THREADS=1` and default settings for other thread pools.

Size counts points or polygon vertices excluding closure. Regular polygons use probes at the center, a vertex, outside the bounds and inside the bounds but outside the polygon. The point index uses uniform samples in the unit square. Axis-aligned rectangle queries over points have the same exact and bounding box matches. This equivalence does not generalize to arbitrary shapes.

A `first` case reconstructs a geometry from WKB outside the timer. Other cases reuse objects. Results are released inside the timed region, including the index in a build measurement. The script did not explicitly prepare Shapely geometries. Separate processes measured [peak memory](history/peak-memory.csv).

## API correspondence

| Task | notshapely and Shapely | gometry | What the comparison checks |
| --- | --- | --- | --- |
| Points, lines, polygons, multipart shapes and collections | `from_wkt` and `from_wkb` | Same names, planar input without CRS | Parse the same WKT independently. Check empty state, validity, area, length and nonempty bounds |
| Measurements | `area`, `length`, `bounds`, `centroid` attributes | First three as attributes, `centroid()` as a method | Empty bounds may be `None` or a tuple of NaNs |
| Predicates and distance | Module functions | Same names | Boundaries and holes for containment, covering, intersection, contact, crossing, overlap, disjointness and distance |
| Linear referencing | `line_interpolate_point` and `line_locate_point` | `line_interpolate` and `line_locate` methods | Single lines, absolute and normalized distances, repeated vertices |
| Construction | `convex_hull`, `envelope`, `simplify`, `buffer` | Methods with the same names | Select DP explicitly for simplification. Buffer tolerance differs from `quad_segs`, so the circle check uses area |
| Overlays | `intersection`, `union`, `difference`, `symmetric_difference`, `union_all` | Same names | Shapely topological equality. Timings cover the first four operations on overlapping rectangles |
| Arrays | `points` returns a NumPy object array | `points` returns a GeometryArray | The same N×2 array, distance to a scalar point and a separate Python loop |
| Index | `STRtree.query` checks bounds by default and accepts a predicate | `SpatialIndex.candidates` checks bounds and `query` tests exact intersection by default | Compare a unique nearest index after accounting for scalar and array results |
| Serialization | `from_*` and `to_*` | `from_*` and `obj.to_*` | Read GeoJSON with `crs=None`. Default WKT precisions and lengths may differ. Check area after a round trip |

## Scope of the original comparison

Construction, distance on existing points and construction followed by distance appear as separate cases. Projection workloads use different probe locations on straight and curved lines. The measurements alone cannot separate curvature from probe placement or index state.

The initial build had no Polyline codec. The CSV includes gometry and polyline-rs measurements for that format. They use different input and return types. For the released API, including point decoding, rounding and the optional Z extension, see the [Polyline tutorial](../src/notshapely/tutorial.md#google-polyline).
