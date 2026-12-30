# Benchmarks

Run the complete suite from the repository root on Linux or macOS with uv, CMake and a C++17 compiler.

```sh
make benchmark_docs
```

The target builds the checkout, installs comparison packages in `.venv`, runs interoperability tests and calls [benchmark_docs.py](../scripts/benchmark_docs.py). The script runs each suite, records the environment and process measurements, and replaces the marked tables in these reports. A failing benchmark leaves the previous measurements in place.

| Report | Contents | Run just this suite |
| --- | --- | --- |
| [Geometry and indexes](#geometry-batches-and-frame-updates) | Cache use, scalar and batch calls, frame updates, Flatbush and RBush | `make benchmark` |
| [Spatial indexes](spatial-indexes.md) | Geobuf indexing and queries, rectangle trees, batch output, nearest neighbors and binary exchange with geoindex-rs and rstar-python | `make benchmark_spatial` |
| [Planar geometry](planar-performance.md) | Point indexes, overlays, linear referencing, I/O, Polyline and memory | `make benchmark_gometry` |
| [Line queries](line-performance.md) | Bounding boxes, exact intersections, clipping and projection | `make benchmark_fast_crossing` |
| [Coordinate transforms](coordinate-transforms.md) | ENU and GCJ-02 time and numerical error | `make benchmark_transforms` |

Individual targets print measurements without editing documentation. Set `FAST_CROSSING=/path/to/wheel.whl` to supply a local fast-crossing build of the required version.

## Comparing two builds

To include a baseline, pass the Python executable from an environment with the earlier notshapely build. Use matching Python and comparison package versions. Both interpreters run the scripts from this checkout on the same machine. The baseline must support the operations under test.

```sh
make benchmark_docs BASELINE=/path/to/previous/venv/bin/python BASELINE_REF=fd4faaf BENCHMARK_RUNS=7
```

The script alternates which build runs first. Reference library measurements come from the current build's processes. **Baseline / current** divides the two medians before display rounding. A ratio above one means the current measurement is lower. The accuracy checks always use the current build. Set the optional `BASELINE_REF` to the revision used for that wheel, especially when both builds have the same package version. Omit `BASELINE` for a fresh report without a previous build.

Each case runs in three processes per build by default. Increase `BENCHMARK_RUNS` on a busy machine to make the median less sensitive to a single slow process. The CSV files keep all process measurements. Offline rendering reads the saved process count.

## WebAssembly transfers

Run `make npm-test` and then `python3 benchmarks/wasm/transfer.py` with Node on the path. This separate check measures the public JavaScript methods for WKB, MessagePack, Geobuf and typed coordinate arrays. Each measurement uses the same 4,096-row XYZ LineString. It includes the copy between WASM memory and a JavaScript array. Each warmup starts with a separate LineString whose X, Y and Z values differ from the source. For encoders, the script decodes the returned bytes into that target. For decoders and coordinate updates, it checks the target directly. The snapshot check compares every float64 ordinate. Setup and validation run outside the timer. The output reports the median time per call from seven rounds of five calls.

## Updating tables without timing

The checked-in CSV files contain one column per process for timed operations and memory. [Environment metadata](benchmark-environment.csv) records the versions and process count. To edit the layout, update the generator and keep explanatory text outside the `benchmark:begin` and `benchmark:end` markers. Both commands below use only the Python standard library.

```sh
python3 scripts/benchmark_docs.py --render-only
make benchmark_docs_check
```

The first command regenerates tables from saved measurements. The second exits with an error if the tables differ and leaves files unchanged. Commit the Markdown, CSV files and environment metadata together.

## Reading a result

- Each timing is the median of seven rounds per process, followed by the median across processes. The CSV files store per-process medians in microseconds. Dashes indicate that the suite did not measure a corresponding operation.
- Timings include Python call overhead and disposal of temporary results. Fixed seeds keep inputs comparable. `RAYON_NUM_THREADS=1` limits Rayon. Other thread pools use their defaults. Small differences can reflect machine load, allocator state or timer resolution. Compare the individual runs before interpreting a change.
- In [geometry.py](../benchmarks/geometry.py), size counts polygon vertices, input sites or points per frame. Cold and warm area reads use the same loop over a batch of polygons. Construction is outside the timed section. The STRtree rows use 128 query Points and 1,024 indexed Points, read from the same WKT in each library. `nearest.128` returns one ID per query. `tree.query_nearest.128` includes all matches and their distances. `tree.dwithin.128` uses a reversed array of radii ranging from 0.25 to 0.02. Frame updates use a collection of 64 lines with 64 points each and verify that updating and rebuilding give identical Geobuf bytes.
- `area.points` and `length.points` time a whole array of 16,384 distinct points. The zero results make the cost of traversing the array visible. `bounds.reversed` reads the same points in reverse order. `is_empty.broadcast` repeats 64 alternating empty and nonempty polygons across 256 columns. Each library reads the same WKT independently and checks every output before timing.
- `from_wkb.broadcast` reads 4,096 points from four repeated rows of reversed WKB values. `get_num_coordinates.batch` counts the coordinates of the resulting objects. Each output geometry is checked against the corresponding input point.
- `is_valid_input.broadcast` classifies 16,384 object slots in a reversed, broadcast array of points, missing values and integers. The size counts output elements.
- `intersection_all.repeated` intersects 1,024 copies of a single point in a broadcast view. The output stays small so the timing captures reduction overhead.
- `union_all.axis` reduces 64 broadcast columns in a reversed array along axis 0. Each column contains one point and 1,023 missing values. Size counts input slots.
- `segment.pairs` measures one array of 4,096 distances between translated two-point lines. `segment.path` measures one distance from a short segment to a 4,096-vertex sinusoidal line after warming the line index. Both libraries parse the same WKT independently.
- The `ragged.*` rows convert 128 XYZ lines or 512 XY multipolygons to and from contiguous coordinates plus offsets. Size counts coordinate rows. Both libraries parse the same WKT independently. The benchmark checks the arrays and each reconstructed geometry before timing.
- `as_numpy.collection` snapshots the 64-line feature collection. `as_numpy.view` reads the same 4,096 XYZ rows through a single feature geometry view. `coords.indexed` returns coordinates and source indices for an array of the 64 lines. All three include output allocation.
- The `.array` constructor cases time a single geometry built from a contiguous float64 XY array. Size counts input rows. Each library receives the same open sequence. The benchmark checks the output coordinates, including automatic ring closure, before timing.
- The `line_locate_point.128` and `line_interpolate_point.128` rows time 128 projections or interpolations on the same line. Size counts line vertices. Each library reads the same WKT independently. The correctness checks warm the line index before measurement. Versions 0.4.1 and 0.5.0 use 128 scalar calls and `np.fromiter` to build the result array. Starting with 0.6.0, notshapely and Shapely both use one array call.
- The `polygon.distance` and `polygon.dwithin` rows use a five-lobed polygon with a hole. Size counts outer edges and the hole has half as many edges. The two libraries read the same WKT independently. Each `first` timing starts with a fresh WKB decode outside the timer. Warm scalar queries reuse that geometry. The `128` cases time a whole array of interior, boundary, hole and exterior probes. The distance threshold is 0.03.
- In [extras.py](../benchmarks/extras.py), the reset case includes invalidating a polygon's cache. Its size counts edges. The containment and tree rows count input points. Batched containment is timed per point for separate XY columns, interleaved pairs and Points tested against a broadcast polygon. Each library parses the same polygon and Point WKTs independently. Index builds are timed per tree, searches and nearest-neighbor queries per request.
- `dwithin.broadcast` reports time per comparison over a column of 256 Points and a reversed row of 256 float32 radii. Size counts the 65,536 output elements. Each library parses the Points and the origin from the same WKT.

Point-to-polygon distance uses a [cached index](../src/notshapely/include/polygon_query.hpp) over the ring segments. An interior or boundary point has zero distance. Outside the shell the search visits the exterior ring. Inside a hole it visits that hole's ring. These shortcuts assume valid polygon topology. Point containment can reuse horizontal stripes of edges. Replacing coordinates or calling `destroy_prepared` clears the corresponding caches.

## Historical measurements

The archive preserves the [initial comparison](gometry-comparison.md), [paired planar comparison](gometry-optimization.md), [0.3.0 results](gometry-0.3.0.md) and [0.4.0 measurements](history/README.md). These runs used different revisions and workloads. Regeneration leaves the archive unchanged.

<!-- benchmark:begin -->

## Measurement environment

| Setting | Value |
| --- | ---: |
| Python | 3.12.10 |
| numpy | 2.5.5 |
| mpmath | 1.3.0 |
| arro3-core | 0.9.1 |
| notshapely | 0.6.0 |
| shapely | 2.2.0 |
| gometry | 4.0.0 |
| geoindex-rs | 0.2.1 |
| rstar-python | 0.3.0 |
| polyline-rs | 3.0.2 |
| fast-crossing | 0.2.1 |
| pybind11-coordtransform | 0.1.3 |
| Baseline | 0.5.0 |
| Baseline revision | fd4faaf |
| System | macOS 27.3 (arm64) |
| Processes per case | 7 |
| CPU | Apple M3 |

## Geometry, batches and frame updates

Time (µs) · [All 72 cases](geometry.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `area.cold` | 64 | 0.0898 | 0.0866 | — | 0.96× |
| `area.warm` | 64 | 0.0234 | 0.0241 | — | 1.03× |
| `area` | 64 | 0.0357 | 0.0359 | 0.1118 | 1.01× |
| `length` | 64 | 0.0355 | 0.0352 | 0.1138 | 0.99× |
| `bounds` | 64 | 0.0580 | 0.0581 | 0.6843 | 1.00× |
| `centroid` | 64 | 0.1047 | 0.1089 | 0.5958 | 1.04× |
| `contains` | 64 | 0.0468 | 0.0472 | 0.3731 | 1.01× |
| `feature.contains` | 64 | 0.0500 | 0.0503 | 0.9735 | 1.01× |
| `distance` | 64 | 0.0533 | 0.0521 | 0.3055 | 0.98× |
| `area.cold` | 1,024 | 0.8932 | 0.8626 | — | 0.97× |
| `area.warm` | 1,024 | 0.0234 | 0.0241 | — | 1.03× |
| `area` | 1,024 | 0.0350 | 0.0347 | 0.8363 | 0.99× |
| `length` | 1,024 | 0.0356 | 0.0348 | 0.7187 | 0.98× |
| `bounds` | 1,024 | 0.0585 | 0.0575 | 0.7104 | 0.98× |
| `centroid` | 1,024 | 0.1043 | 0.1073 | 3.63 | 1.03× |
| `contains` | 1,024 | 0.0449 | 0.0454 | 1.46 | 1.01× |
| `feature.contains` | 1,024 | 0.0477 | 0.0482 | 2.05 | 1.01× |
| `distance` | 1,024 | 0.0507 | 0.0504 | 2.20 | 0.99× |
| `area.cold` | 4,096 | 3.59 | 3.48 | — | 0.97× |
| `area.warm` | 4,096 | 0.0241 | 0.0241 | — | 1.00× |
| `area` | 4,096 | 0.0352 | 0.0352 | 3.27 | 1.00× |
| `length` | 4,096 | 0.0354 | 0.0346 | 2.63 | 0.98× |
| `bounds` | 4,096 | 0.0585 | 0.0595 | 0.7619 | 1.02× |
| `centroid` | 4,096 | 0.1053 | 0.1071 | 10.88 | 1.02× |
| `contains` | 4,096 | 0.0433 | 0.0451 | 4.90 | 1.04× |
| `feature.contains` | 4,096 | 0.0471 | 0.0469 | 5.80 | 1.00× |
| `distance` | 4,096 | 0.0506 | 0.0512 | 8.27 | 1.01× |
| `polygon.distance.inside.first` | 128 | 0.5000 | 0.5000 | 0.5840 | 1.00× |
| `polygon.distance.inside` | 128 | 0.0950 | 0.0963 | 0.4262 | 1.01× |
| `polygon.distance.hole.first` | 128 | 0.7500 | 0.7500 | 1.33 | 1.00× |
| `polygon.distance.hole` | 128 | 0.3643 | 0.3635 | 1.08 | 1.00× |
| `polygon.distance.outside.first` | 128 | 0.5000 | 0.5000 | 0.6670 | 1.00× |
| `polygon.distance.outside` | 128 | 0.1321 | 0.1243 | 0.5091 | 0.94× |
| `polygon.distance.128` | 128 | 17.14 | 17.40 | 79.60 | 1.02× |
| `polygon.dwithin.128` | 128 | 21.78 | 22.09 | 56.50 | 1.01× |
| `polygon.distance.inside.first` | 4,096 | 6.75 | 6.88 | 8.08 | 1.02× |
| `polygon.distance.inside` | 4,096 | 0.1424 | 0.1423 | 7.78 | 1.00× |
| `polygon.distance.hole.first` | 4,096 | 8.67 | 8.83 | 24.79 | 1.02× |
| `polygon.distance.hole` | 4,096 | 0.5382 | 0.5486 | 25.06 | 1.02× |
| `polygon.distance.outside.first` | 4,096 | 6.83 | 6.83 | 8.25 | 1.00× |
| `polygon.distance.outside` | 4,096 | 0.1909 | 0.1840 | 8.09 | 0.96× |
| `polygon.distance.128` | 4,096 | 38.12 | 38.29 | 1648.21 | 1.00× |
| `polygon.dwithin.128` | 4,096 | 43.42 | 43.25 | 1211.54 | 1.00× |
| `polygon.distance.inside.first` | 65,536 | 100.88 | 101.33 | 122.50 | 1.00× |
| `polygon.distance.inside` | 65,536 | 0.1666 | 0.1719 | 121.46 | 1.03× |
| `polygon.distance.hole.first` | 65,536 | 123.46 | 123.33 | 380.83 | 1.00× |
| `polygon.distance.hole` | 65,536 | 1.19 | 1.19 | 379.67 | 1.00× |
| `polygon.distance.outside.first` | 65,536 | 100.46 | 101.08 | 123.92 | 1.01× |
| `polygon.distance.outside` | 65,536 | 0.4636 | 0.4531 | 122.84 | 0.98× |
| `polygon.distance.128` | 65,536 | 96.92 | 96.04 | 25644.71 | 0.99× |
| `polygon.dwithin.128` | 65,536 | 101.38 | 101.88 | 18992.04 | 1.00× |
| `LineString.array` | 8 | 0.3552 | 2.40 | 1.71 | 6.75× |
| `LinearRing.array` | 8 | 0.3583 | 2.65 | 1.70 | 7.39× |
| `MultiPoint.array` | 8 | 0.3469 | 2.45 | 4.83 | 7.05× |
| `Polygon.array` | 8 | 0.3958 | 3.35 | 3.47 | 8.47× |
| `LineString.array` | 4,096 | 3.54 | 1036.21 | 11.43 | 292.41× |
| `LinearRing.array` | 4,096 | 3.56 | 1052.38 | 32.76 | 295.50× |
| `MultiPoint.array` | 4,096 | 3.56 | 1030.23 | 486.50 | 289.70× |
| `Polygon.array` | 4,096 | 3.60 | 1267.36 | 37.71 | 352.25× |
| `line_locate_point.128` | 1,024 | 17.62 | 23.43 | 1456.97 | 1.33× |
| `line_interpolate_point.128` | 1,024 | 14.31 | 23.57 | 552.69 | 1.65× |
| `distance.batch` | 1,024 | 7.45 | 7.70 | 17.88 | 1.03× |
| `coords.batch` | 1,024 | 9.64 | 9.67 | 40.39 | 1.00× |
| `nearest.128` | 1,024 | 32.05 | 31.97 | 110.09 | 1.00× |
| `from_wkb` | 1,024 | 0.7146 | 0.7146 | 8.24 | 1.00× |
| `to_wkb` | 1,024 | 0.4521 | 0.4417 | 21.43 | 0.98× |
| `buffer` | 1,024 | 1.97 | 1.99 | 6.47 | 1.01× |
| `line_locate_point` | 1,024 | 3.52 | 3.49 | 22.20 | 0.99× |
| `from_geobuf` | 1,024 | 9.85 | 16.20 | — | 1.65× |
| `set_coordinates` | 4,096 | 12.54 | 12.44 | — | 0.99× |
| `update + encode` | 4,096 | 98.28 | 98.54 | — | 1.00× |
| `rebuild + encode` | 4,096 | 800.59 | 1993.12 | — | 2.49× |

| Vertices | notshapely area, cold / warm |
| --- | ---: |
| 64 | 3.84× |
| 1,024 | 38.17× |
| 4,096 | 148.88× |

## Point queries and bounding box indexes

Time (µs) · [All 8 cases](extras.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `contains_xy.reset + first` | 4,096 | 25.47 | 25.23 | — | 0.99× |
| `contains_xy.per_point` | 10,000 | 0.0152 | 0.0191 | 0.0574 | 1.26× |
| `Flatbush.build` | 10,000 | 403.88 | 398.62 | — | 0.99× |
| `Flatbush.search` | 10,000 | 0.3496 | 0.3462 | — | 0.99× |
| `Flatbush.nearest.5` | 10,000 | 0.7543 | 0.7635 | — | 1.01× |
| `RBush.build` | 10,000 | 991.17 | 987.25 | — | 1.00× |
| `RBush.search` | 10,000 | 0.3079 | 0.3070 | — | 1.00× |
| `RBush.nearest.5` | 10,000 | 0.6967 | 0.7036 | — | 1.01× |

<!-- benchmark:end -->
