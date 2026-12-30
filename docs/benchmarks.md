# Benchmarks

The [0.7.0 comparison](history/README.md#070-results) covers faster line queries and ragged arrays, the cost of reading distinct points, WebAssembly transfers and peak memory during Geobuf indexing.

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
make benchmark_docs BASELINE=/path/to/previous/venv/bin/python BASELINE_REF=ecee9db BENCHMARK_RUNS=15
```

The script alternates which build runs first. Reference library measurements come from the current build's processes. **Baseline / current** divides the two medians before display rounding. A ratio above one means the current measurement is lower. The accuracy checks always use the current build. Set the optional `BASELINE_REF` to the revision used for that wheel, especially when both builds have the same package version. Omit `BASELINE` for a fresh report without a previous build.

Each case runs in three processes per build by default. Increase `BENCHMARK_RUNS` on a busy machine to make the median less sensitive to a single slow process. The CSV files keep all process measurements. Offline rendering reads the saved process count.

## WebAssembly transfers

Run `make npm-test` and then `python3 benchmarks/wasm/transfer.py` with Node on the path. This separate check measures the public JavaScript methods for WKB, MessagePack, Geobuf and typed coordinate arrays. Each measurement uses the same 4,096-row XYZ LineString. It includes the copy between WASM memory and a JavaScript array. Each warmup starts with a separate LineString whose X, Y and Z values differ from the source. For encoders, the script decodes the returned bytes into that target. For decoders and coordinate updates, it checks the target directly. The snapshot check compares every float64 ordinate. Setup and validation run outside the timer. The output reports the median time per call from seven rounds of five calls. The [0.7.0 transfer results](history/README.md#webassembly-transfers) include all seven process measurements for each version.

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

The archive preserves the [initial comparison](gometry-comparison.md), [paired planar comparison](gometry-optimization.md), [0.3.0 results](gometry-0.3.0.md) and [0.4.0 through 0.6.0 measurements](history/README.md). These runs used different revisions and workloads. Regeneration leaves the archive unchanged.

<!-- benchmark:begin -->

## Measurement environment

| Setting | Value |
| --- | ---: |
| Python | 3.12.10 |
| numpy | 2.5.5 |
| mpmath | 1.3.0 |
| arro3-core | 0.9.1 |
| notshapely | 0.7.0 |
| shapely | 2.2.0 |
| gometry | 4.0.0 |
| geoindex-rs | 0.2.1 |
| rstar-python | 0.3.0 |
| polyline-rs | 3.0.2 |
| fast-crossing | 0.2.1 |
| pybind11-coordtransform | 0.1.3 |
| Baseline | 0.6.3 |
| Baseline revision | ecee9db |
| System | macOS 27.3 (arm64) |
| Processes per case | 15 |
| CPU | Apple M3 |

## Geometry, batches and frame updates

Time (µs) · [All 92 cases](geometry.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `area.cold` | 64 | 0.0866 | 0.0892 | — | 1.03× |
| `area.warm` | 64 | 0.0228 | 0.0234 | — | 1.03× |
| `area` | 64 | 0.0349 | 0.0353 | 0.1106 | 1.01× |
| `length` | 64 | 0.0349 | 0.0349 | 0.1132 | 1.00× |
| `bounds` | 64 | 0.0581 | 0.0567 | 0.6963 | 0.98× |
| `centroid` | 64 | 0.0873 | 0.0873 | 0.6066 | 1.00× |
| `contains` | 64 | 0.0468 | 0.0465 | 0.3781 | 0.99× |
| `feature.contains` | 64 | 0.0509 | 0.0499 | 0.9822 | 0.98× |
| `distance` | 64 | 0.0511 | 0.0522 | 0.3101 | 1.02× |
| `area.cold` | 1,024 | 0.8893 | 0.8906 | — | 1.00× |
| `area.warm` | 1,024 | 0.0221 | 0.0228 | — | 1.03× |
| `area` | 1,024 | 0.0347 | 0.0343 | 0.8340 | 0.99× |
| `length` | 1,024 | 0.0347 | 0.0339 | 0.7063 | 0.98× |
| `bounds` | 1,024 | 0.0587 | 0.0568 | 0.7257 | 0.97× |
| `centroid` | 1,024 | 0.0867 | 0.0872 | 6.12 | 1.01× |
| `contains` | 1,024 | 0.0452 | 0.0442 | 1.46 | 0.98× |
| `feature.contains` | 1,024 | 0.0484 | 0.0476 | 2.06 | 0.98× |
| `distance` | 1,024 | 0.0496 | 0.0500 | 2.20 | 1.01× |
| `area.cold` | 4,096 | 3.48 | 3.55 | — | 1.02× |
| `area.warm` | 4,096 | 0.0228 | 0.0234 | — | 1.03× |
| `area` | 4,096 | 0.0337 | 0.0339 | 3.16 | 1.01× |
| `length` | 4,096 | 0.0339 | 0.0337 | 2.60 | 0.99× |
| `bounds` | 4,096 | 0.0575 | 0.0562 | 0.7445 | 0.98× |
| `centroid` | 4,096 | 0.0831 | 0.0836 | 10.77 | 1.01× |
| `contains` | 4,096 | 0.0425 | 0.0424 | 4.89 | 1.00× |
| `feature.contains` | 4,096 | 0.0457 | 0.0454 | 5.61 | 0.99× |
| `distance` | 4,096 | 0.0482 | 0.0476 | 8.17 | 0.99× |
| `polygon.distance.inside.first` | 128 | 0.5000 | 0.5000 | 0.5830 | 1.00× |
| `polygon.distance.inside` | 128 | 0.0886 | 0.0950 | 0.4197 | 1.07× |
| `polygon.distance.hole.first` | 128 | 0.7500 | 0.7500 | 1.29 | 1.00× |
| `polygon.distance.hole` | 128 | 0.3600 | 0.3770 | 1.07 | 1.05× |
| `polygon.distance.outside.first` | 128 | 0.5000 | 0.5000 | 0.6250 | 1.00× |
| `polygon.distance.outside` | 128 | 0.1313 | 0.1310 | 0.5022 | 1.00× |
| `polygon.distance.128` | 128 | 15.40 | 15.57 | 79.16 | 1.01× |
| `polygon.dwithin.128` | 128 | 15.40 | 19.99 | 56.12 | 1.30× |
| `polygon.distance.inside.first` | 4,096 | 8.00 | 7.88 | 8.04 | 0.98× |
| `polygon.distance.inside` | 4,096 | 0.1320 | 0.1389 | 7.78 | 1.05× |
| `polygon.distance.hole.first` | 4,096 | 10.00 | 9.79 | 24.71 | 0.98× |
| `polygon.distance.hole` | 4,096 | 0.5486 | 0.5070 | 24.53 | 0.92× |
| `polygon.distance.outside.first` | 4,096 | 8.12 | 8.17 | 8.12 | 1.01× |
| `polygon.distance.outside` | 4,096 | 0.1875 | 0.1875 | 7.98 | 1.00× |
| `polygon.distance.128` | 4,096 | 37.08 | 35.71 | 1631.62 | 0.96× |
| `polygon.dwithin.128` | 4,096 | 36.88 | 40.58 | 1194.38 | 1.10× |
| `polygon.distance.inside.first` | 65,536 | 130.29 | 128.62 | 121.42 | 0.99× |
| `polygon.distance.inside` | 65,536 | 0.1666 | 0.1719 | 120.98 | 1.03× |
| `polygon.distance.hole.first` | 65,536 | 151.08 | 147.33 | 378.08 | 0.98× |
| `polygon.distance.hole` | 65,536 | 1.25 | 1.19 | 378.39 | 0.95× |
| `polygon.distance.outside.first` | 65,536 | 128.83 | 127.88 | 123.17 | 0.99× |
| `polygon.distance.outside` | 65,536 | 0.4740 | 0.4375 | 122.60 | 0.92× |
| `polygon.distance.128` | 65,536 | 101.38 | 96.00 | 25590.46 | 0.95× |
| `polygon.dwithin.128` | 65,536 | 101.29 | 100.08 | 18726.96 | 0.99× |
| `LineString.array` | 8 | 0.3219 | 0.3240 | 1.68 | 1.01× |
| `LinearRing.array` | 8 | 0.3187 | 0.3281 | 1.71 | 1.03× |
| `MultiPoint.array` | 8 | 0.3250 | 0.3229 | 4.92 | 0.99× |
| `Polygon.array` | 8 | 0.3510 | 0.3573 | 3.47 | 1.02× |
| `LineString.array` | 4,096 | 3.51 | 3.55 | 11.22 | 1.01× |
| `LinearRing.array` | 4,096 | 3.50 | 3.56 | 32.51 | 1.02× |
| `MultiPoint.array` | 4,096 | 3.51 | 3.53 | 481.26 | 1.00× |
| `Polygon.array` | 4,096 | 3.54 | 3.72 | 37.09 | 1.05× |
| `line_locate_point.128` | 1,024 | 15.86 | 16.03 | 1408.27 | 1.01× |
| `line_interpolate_point.128` | 1,024 | 11.95 | 11.83 | 516.27 | 0.99× |
| `area.points` | 16,384 | 58.17 | 54.08 | 45.38 | 0.93× |
| `length.points` | 16,384 | 58.05 | 53.94 | 45.33 | 0.93× |
| `bounds.reversed` | 16,384 | 49.78 | 83.02 | 101.36 | 1.67× |
| `is_empty.broadcast` | 16,384 | 40.41 | 273.25 | 105.03 | 6.76× |
| `from_wkb.broadcast` | 4,096 | 232.95 | 312.77 | 465.60 | 1.34× |
| `get_num_coordinates.batch` | 4,096 | 17.36 | 124.19 | 12.90 | 7.16× |
| `is_valid_input.broadcast` | 16,384 | 79.40 | 390.31 | 69.57 | 4.92× |
| `intersection_all.repeated` | 1,024 | 186.57 | 230.46 | 217.44 | 1.24× |
| `union_all.axis` | 65,536 | 111.93 | 458.05 | 111.86 | 4.09× |
| `distance.batch` | 1,024 | 6.32 | 6.33 | 17.49 | 1.00× |
| `coords.batch` | 1,024 | 9.46 | 14.30 | 41.12 | 1.51× |
| `nearest.128` | 1,024 | 85.58 | 87.85 | 106.46 | 1.03× |
| `tree.dwithin.128` | 1,024 | 24.65 | 32.76 | 75.08 | 1.33× |
| `tree.query_nearest.128` | 1,024 | 85.01 | 85.44 | 106.58 | 1.01× |
| `from_wkb` | 1,024 | 0.6875 | 0.6875 | 7.91 | 1.00× |
| `to_wkb` | 1,024 | 0.3833 | 0.4270 | 20.37 | 1.11× |
| `buffer` | 1,024 | 1.61 | 1.65 | 6.00 | 1.02× |
| `line_locate_point` | 1,024 | 3.42 | 3.46 | 21.70 | 1.01× |
| `from_geobuf` | 1,024 | 9.85 | 10.24 | — | 1.04× |
| `segment.pairs` | 4,096 | 126.40 | 246.79 | 430.40 | 1.95× |
| `segment.path` | 4,096 | 1.15 | 52.57 | 63.23 | 45.66× |
| `as_numpy.collection` | 4,096 | 2.71 | 12.29 | — | 4.53× |
| `as_numpy.view` | 4,096 | 1.77 | 17.04 | — | 9.62× |
| `coords.indexed` | 4,096 | 4.08 | 12.68 | — | 3.11× |
| `set_coordinates` | 4,096 | 5.21 | 8.62 | — | 1.65× |
| `update + encode` | 4,096 | 75.01 | 78.49 | — | 1.05× |
| `rebuild + encode` | 4,096 | 590.65 | 586.52 | — | 0.99× |
| `ragged.line.encode` | 4,096 | 11.08 | 414.46 | 33.00 | 37.39× |
| `ragged.line.decode` | 4,096 | 22.25 | 454.66 | 42.16 | 20.44× |
| `ragged.multipolygon.encode` | 4,096 | 21.94 | 578.97 | 349.54 | 26.39× |
| `ragged.multipolygon.decode` | 4,096 | 119.26 | 684.18 | 150.36 | 5.74× |

| Vertices | notshapely area, cold / warm |
| --- | ---: |
| 64 | 3.80× |
| 1,024 | 40.24× |
| 4,096 | 152.82× |

## Point queries and bounding box indexes

Time (µs) · [All 12 cases](extras.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `contains_xy.reset + first` | 4,096 | 25.57 | 25.50 | — | 1.00× |
| `contains_xy.per_point` | 10,000 | 0.0144 | 0.0163 | 0.0576 | 1.13× |
| `contains_xy.interleaved` | 10,000 | 0.0132 | 0.0146 | 0.0575 | 1.11× |
| `contains.points` | 10,000 | 0.0253 | 0.0275 | 0.0557 | 1.09× |
| `within.broadcast` | 10,000 | 0.0289 | 0.0455 | 3.60 | 1.57× |
| `dwithin.broadcast` | 65,536 | 0.0074 | 0.0351 | 0.0142 | 4.74× |
| `Flatbush.build` | 10,000 | 289.17 | 284.92 | — | 0.99× |
| `Flatbush.search` | 10,000 | 0.2976 | 0.3001 | — | 1.01× |
| `Flatbush.nearest.5` | 10,000 | 0.6689 | 0.6730 | — | 1.01× |
| `RBush.build` | 10,000 | 838.04 | 841.04 | — | 1.00× |
| `RBush.search` | 10,000 | 0.2744 | 0.2704 | — | 0.99× |
| `RBush.nearest.5` | 10,000 | 0.6490 | 0.6552 | — | 1.01× |

<!-- benchmark:end -->
