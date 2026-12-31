# Compatibility with Shapely 2.2.0

Development uses `../shapely/` for API examples and the released Shapely 2.2.0 package for differential tests. notshapely uses C++17, Mapbox and Boost.Geometry. Running the package requires NumPy and works without Shapely or GEOS.

## Verification

- `make test` builds the extension and runs pytest. Installing pybind11-geobuf enables additional interoperability tests for indexes.
- The [Python 3.9 CI job](../.github/workflows/pip.yml) uses Shapely 2.0.7. Its older GeoJSON writer omits Z and cannot encode empty points. Its transform API lacks per-sequence callbacks, separate coordinate arguments and automatic dimension grouping. For these cases the tests check the source coordinates, callback shapes and expected dimensions directly. The Python 3.11–3.13 jobs compare against Shapely 2.2.0.
- [The API inventory](../tests/test_coverage.py) checks for a callable with the same name as each public top-level function identified by `inspect.isfunction` in Shapely. This checks names only. Individual tests cover signatures, return types and behavior.
- [Benchmarks](benchmarks.md) cover scalar operations, arrays, indexes, serialization, linear referencing, Polyline and coordinate transforms. Each comparison uses operation-specific checks for topology, numeric tolerances, types, indices or encoded bytes.
- Tests allow differences in starting vertices, ring orientation, part order and the order of equally distant candidates where the API permits them.

## Adapting upstream tests

`reference/shapely/tests` contains an unmodified snapshot of the upstream 2.3 development tests. Running these files directly exercises Shapely itself. Some development exceptions are unavailable in 2.2.0. The default pytest directory is `tests/`. Run `make test` or, after building, select suites with `.venv/bin/python -m pytest tests/test_wkt_parity.py tests/test_upstream_predicates.py`.

- The WKT differential tests extract valid XY and XYZ string literals from upstream Python sources. Each library parses the same WKT independently. Tests compare metadata, measurements, predicates, set operations and geometry results. Reading an empty point's coordinates raises `ValueError` in notshapely and `GEOSException` in Shapely.
- Predicate tests reuse upstream parameter tables and array assertions and compare each value. Set operation tests check shape, geometry type and topological equality.
- The original snapshot is excluded from pass counts. Coverage is partial for M/ZM, non-finite values, EMPTY components in multipart geometries, GEOS-specific exceptions, plotting and legacy pickles.

## Selected APIs

The test names below refer to modules in [tests](../tests/).

| Task | Examples | Python tests |
| --- | --- | --- |
| Constructors, types, coordinates and rings | points, box, get_point, get_geometry, force_3d, orient_polygons | test_accessors, test_collections |
| Broadcasting and reductions | distance, contains, dwithin, equals_exact, union_all, intersection_all, total_bounds | test_accessors, test_operations, test_collections, test_predicate_arrays |
| Formats and transforms | from_wkt, to_wkb, from_geojson, to_ragged_array, transform, transform_coordseq | test_interchange, test_ragged, test_coordinate_callbacks |
| Google Polyline extension | from_polyline, to_polyline, geometry.to_polyline | test_polyline, test_gometry |
| extras and GeoJSON coordinate transforms | lla2enu_cheap, enu2lla_cheap, wgs84_to_gcj02, gcj02_to_wgs84 | test_coordinate_transforms, test_coordinate_transform_compat |
| Array extensions in extras | convex_hull_indexes, concave_hull, densify_polyline, lla2ecef, ecef2enu, apply_transform | test_array_extras |
| Predicates and measurements | relate, crosses, touches, minimum_clearance, shortest_line | test_analysis, test_metrics |
| Linear arrays | line_interpolate_point, line_locate_point, line_merge, segmentize, simplify, remove_repeated_points | test_linear_arrays |
| Constructive operations | buffer, segmentize, simplify, minimum_rotated_rectangle, maximum_inscribed_circle | test_analysis, test_metrics, test_editing |
| Linework and triangulation | node, polygonize_full, split, make_valid, delaunay_triangles, voronoi_polygons | test_linework, test_triangles |
| Coverage and offsets | coverage_is_valid, coverage_clean, coverage_simplify, offset_curve | test_coverage |
| Spatial indexes | STRtree.query, nearest, query_nearest | test_tree, test_line_windows |
| [Rectangle index extensions](spatial-indexes.md) | Flatbush.search_batch, Flatbush.from_bytes, RBush.load | test_extras, test_spatial_indexes |

## Known differences

- Geometry and Feature are mutable. `Feature.geometry()` returns a live `GeometryView` whose custom properties update the feature. The view does not allow coordinate setters or coordinate transforms. `properties()` and `custom_properties()` return Python snapshots. `_properties_()` and `_custom_properties_()` expose live `ojson` references. `ojson.get(key, default)` returns a C++ value handle for an existing key or the supplied default, and `copy()` on GeoJSON objects and `ojson` returns an independent value copy. Set operations extract the geometry of a Feature and discard its properties. STRtree stores the original input positions and a snapshot at construction. Rebuild it after editing the inputs. `prepare` warms internal caches. The implementation differs from GEOS prepared geometry indexes.
- Planar calculations use XY. Mapbox stores XY and XYZ only. `has_m` returns `False` and `get_m` returns NaN on supported geometries. Mixed dimensions and the treatment of Z in outputs can differ from GEOS. `as_numpy()` is always read-only N×3. `get_coordinates()` defaults to N×2.
- `transform` and `transform_coordseq` preserve Feature and FeatureCollection wrappers and the shape of NumPy inputs, including zero-dimensional arrays. `transform` requires the original coordinate shape. `transform_coordseq` allows a different row count per line or ring and requires the same number of columns. Both return independent values.
- `transform_coordseq` checks ring closure in XY. When all returned Z values are NaN, nonempty parts stay 2D so they can round-trip through GeoJSON and Geobuf. Shapely 2.2 can produce a NaN Z dimension and add a second closing coordinate in this case.
- The package exposes top-level functions and common imports from `geometry` and `strtree`. Some submodules, legacy aliases, exceptions, signatures and GEOS-specific options differ. `setup_signal_checks` sets the interval for Python signal checks in batch loops.
- `STRtree.query` and `query_nearest` return matches sorted by query position and then by tree index. For multidimensional inputs the query positions are flat C-order indices. `nearest` retains the input shape. Pass a scalar radius to `dwithin` for a scalar query. Omit `max_distance` for unrestricted nearest matches. A NaN cutoff is treated as unrestricted.
- `contains_xy` and `intersects_xy` accept geometry arrays, Features and geometry views. Supply X and Y separately or as pairs along the final axis. A scalar geometry and one pair yield a scalar. Missing geometries and non-finite XY pairs yield `False`.
- `dwithin` and `equals_exact` broadcast distances and tolerances against both geometry inputs. Numeric thresholds convert to float64 before broadcasting. For object arrays, missing pairs skip conversion. If a custom `__float__` changes an input, the predicate reads the updated pair.
- Functions support selected forms of NumPy broadcasting. They are ordinary Python callables with varying support for `out`, `where`, `indices`, `axis` and `grid_size`. Linear interpolation and projection support broadcasting and a NumPy array as `out`. Some distance, serialization and construction functions accept scalars only. WKT and WKB support XY and XYZ with `raise` and `ignore` for invalid input.
- WKT preserves `EMPTY` members in `MultiLineString` and `MultiPolygon`, including their order. Empty interior rings are accepted. A polygon with only empty rings becomes `POLYGON EMPTY`. A nonempty hole needs a nonempty shell. `MULTIPOINT EMPTY` is supported, but the Mapbox container requires a coordinate for each member of a nonempty `MultiPoint`.
- In an explicitly three-dimensional `MultiLineString` or `MultiPolygon`, an empty member keeps the collection's Z dimension. GEOS 3.11 can write the first empty member as XY. The [WKT round-trip test](../tests/test_interchange.py) checks that member against a standalone XYZ empty geometry on older GEOS and compares the full WKB directly on the current reference.
- [Ragged arrays](../src/notshapely/tutorial.md#ragged-coordinate-arrays) support Points, LineStrings, Polygons and their multipart types. The decoder accepts a slice of the outer offset array. When no nonempty input supplies Z, the inferred coordinate matrix has two columns. Explicit `include_z=True` always produces three. XY rows are padded with NaN and decode to XY when all Z values in the geometry are missing. Mapbox stores one dimension per multipart geometry.
- Point-to-line and segment distances use [adaptive orientation](line-performance.md) near collinearity. A point just off a line can have a positive distance where Shapely 2.2.0 rounds it to zero. Horizontal and vertical edges use the perpendicular coordinate difference directly, which can retain additional equidistant matches in `query_nearest`. See [distance examples](../tests/test_segment_distances.py).
- Independent algorithms handle complex topology, floating-point tolerances, repair, coverage cleaning and simplification. Nearly collinear or cocircular points, nested rings and narrow gaps can produce different results. Constrained triangulation raises an error if it cannot recover a constraint edge. In one [near-tangent segment test](../tests/test_line_windows.py), Shapely 2.2.0 reports contact. The adaptive orientation test places the segment outside the polygon, consistent with exact arithmetic on its stored coordinates. Tests cover a subset of GEOS degeneracies.
- Noding, Voronoi construction, coverage checks and minimum clearance can involve pairwise traversal. Measure representative large inputs. For spatial searches, use STRtree to filter candidates first.
