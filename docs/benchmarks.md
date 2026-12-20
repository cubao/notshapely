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
make benchmark_docs BASELINE=/path/to/previous/venv/bin/python BASELINE_REF=ca7eda1 BENCHMARK_RUNS=7
```

The script alternates which build runs first. Reference library measurements come from the current build's processes. **Baseline / current** divides the two medians before display rounding. A ratio above one means the current measurement is lower. The accuracy checks always use the current build. Set the optional `BASELINE_REF` to the revision used for that wheel, especially when both builds have the same package version. Omit `BASELINE` for a fresh report without a previous build.

Each case runs in three processes per build by default. Increase `BENCHMARK_RUNS` on a busy machine to make the median less sensitive to a single slow process. The CSV files keep all process measurements. Offline rendering reads the saved process count.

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
- In [geometry.py](../benchmarks/geometry.py), size counts polygon vertices, input sites or points per frame. Cold and warm area reads use the same loop over a batch of polygons. Construction is outside the timed section. `nearest.128` times a batch of queries. Frame updates use a collection of 64 lines with 64 points each and verify that updating and rebuilding give identical Geobuf bytes.
- The `.array` constructor cases time a single geometry built from a contiguous float64 XY array. Size counts input rows. Each library receives the same open sequence. The benchmark checks the output coordinates, including automatic ring closure, before timing.
- The `line_locate_point.128` and `line_interpolate_point.128` rows time 128 projections or interpolations on the same line. Size counts line vertices. Each library reads the same WKT independently. The correctness checks warm the line index before measurement.
- The `polygon.distance` and `polygon.dwithin` rows use a five-lobed polygon with a hole. Size counts outer edges and the hole has half as many edges. The two libraries read the same WKT independently. Each `first` timing starts with a fresh WKB decode outside the timer. Warm scalar queries reuse that geometry. The `128` cases time a whole array of interior, boundary, hole and exterior probes. The distance threshold is 0.03.
- In [extras.py](../benchmarks/extras.py), the reset case includes invalidating a polygon's cache. Its size counts edges. The other rows count input points. Batched containment is timed per point. Index builds are timed per tree, searches and nearest-neighbor queries per request.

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
| notshapely | 0.5.0 |
| shapely | 2.2.0 |
| gometry | 4.0.0 |
| geoindex-rs | 0.2.1 |
| rstar-python | 0.3.0 |
| polyline-rs | 3.0.2 |
| fast-crossing | 0.2.1 |
| pybind11-coordtransform | 0.1.3 |
| Baseline | 0.4.1 |
| Baseline revision | ca7eda1 |
| System | macOS 27.3 (arm64) |
| Processes per case | 7 |
| CPU | Apple M3 |

## Geometry, batches and frame updates

Time (µs) · [All 62 cases](geometry.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `area.cold` | 64 | 0.1237 | 0.1582 | — | 1.28× |
| `area.warm` | 64 | 0.0300 | 0.0313 | — | 1.04× |
| `area` | 64 | 0.0442 | 0.0464 | 0.1387 | 1.05× |
| `length` | 64 | 0.0443 | 0.0461 | 0.1420 | 1.04× |
| `bounds` | 64 | 0.0725 | 0.0768 | 0.9026 | 1.06× |
| `centroid` | 64 | 0.1353 | 0.1403 | 0.5898 | 1.04× |
| `contains` | 64 | 0.0606 | 0.0668 | 0.4962 | 1.10× |
| `feature.contains` | 64 | 0.0627 | 0.0703 | 1.28 | 1.12× |
| `distance` | 64 | 0.0685 | 0.3737 | 0.4002 | 5.46× |
| `area.cold` | 1,024 | 1.40 | 1.49 | — | 1.06× |
| `area.warm` | 1,024 | 0.0325 | 0.0325 | — | 1.00× |
| `area` | 1,024 | 0.0462 | 0.0452 | 1.12 | 0.98× |
| `length` | 1,024 | 0.0460 | 0.0460 | 0.9504 | 1.00× |
| `bounds` | 1,024 | 0.0734 | 0.0745 | 0.9358 | 1.01× |
| `centroid` | 1,024 | 0.1342 | 0.1325 | 4.89 | 0.99× |
| `contains` | 1,024 | 0.0598 | 0.0605 | 1.94 | 1.01× |
| `feature.contains` | 1,024 | 0.0657 | 0.0664 | 2.79 | 1.01× |
| `distance` | 1,024 | 0.0664 | 4.49 | 2.95 | 67.69× |
| `area.cold` | 4,096 | 6.66 | 5.38 | — | 0.81× |
| `area.warm` | 4,096 | 0.0319 | 0.0313 | — | 0.98× |
| `area` | 4,096 | 0.0456 | 0.0461 | 4.32 | 1.01× |
| `length` | 4,096 | 0.0455 | 0.0438 | 3.49 | 0.96× |
| `bounds` | 4,096 | 0.0762 | 0.0758 | 0.9262 | 0.99× |
| `centroid` | 4,096 | 0.1411 | 0.1382 | 14.62 | 0.98× |
| `contains` | 4,096 | 0.0630 | 0.0657 | 6.71 | 1.04× |
| `feature.contains` | 4,096 | 0.0649 | 0.0690 | 7.65 | 1.06× |
| `distance` | 4,096 | 0.0653 | 18.15 | 11.18 | 277.92× |
| `polygon.distance.inside.first` | 128 | 0.6670 | 2.04 | 0.8330 | 3.06× |
| `polygon.distance.inside` | 128 | 0.1291 | 0.8716 | 0.5641 | 6.75× |
| `polygon.distance.hole.first` | 128 | 1.04 | 3.38 | 1.71 | 3.24× |
| `polygon.distance.hole` | 128 | 0.4904 | 2.10 | 1.48 | 4.27× |
| `polygon.distance.outside.first` | 128 | 0.6660 | 2.67 | 0.8750 | 4.00× |
| `polygon.distance.outside` | 128 | 0.1607 | 1.59 | 0.6948 | 9.92× |
| `polygon.distance.128` | 128 | 23.70 | 201.32 | 108.37 | 8.49× |
| `polygon.dwithin.128` | 128 | 29.25 | 207.46 | 76.33 | 7.09× |
| `polygon.distance.inside.first` | 4,096 | 8.88 | 53.71 | 10.92 | 6.05× |
| `polygon.distance.inside` | 4,096 | 0.1840 | 27.57 | 10.48 | 149.85× |
| `polygon.distance.hole.first` | 4,096 | 11.67 | 81.17 | 33.38 | 6.96× |
| `polygon.distance.hole` | 4,096 | 0.7014 | 55.55 | 33.32 | 79.20× |
| `polygon.distance.outside.first` | 4,096 | 9.12 | 71.88 | 11.08 | 7.88× |
| `polygon.distance.outside` | 4,096 | 0.2430 | 44.82 | 10.76 | 184.44× |
| `polygon.distance.128` | 4,096 | 49.54 | 5354.50 | 2237.42 | 108.08× |
| `polygon.dwithin.128` | 4,096 | 56.58 | 5146.33 | 1640.46 | 90.95× |
| `polygon.distance.inside.first` | 65,536 | 149.29 | 909.62 | 183.96 | 6.09× |
| `polygon.distance.inside` | 65,536 | 0.2395 | 442.61 | 182.94 | 1848.06× |
| `polygon.distance.hole.first` | 65,536 | 182.62 | 1327.21 | 541.83 | 7.27× |
| `polygon.distance.hole` | 65,536 | 1.70 | 882.15 | 575.80 | 519.55× |
| `polygon.distance.outside.first` | 65,536 | 147.29 | 1188.33 | 179.83 | 8.07× |
| `polygon.distance.outside` | 65,536 | 0.6197 | 729.24 | 174.07 | 1176.77× |
| `polygon.distance.128` | 65,536 | 130.96 | 86543.38 | 36223.29 | 660.85× |
| `polygon.dwithin.128` | 65,536 | 148.58 | 94893.50 | 28121.88 | 638.65× |
| `distance.batch` | 1,024 | 10.40 | 10.26 | 24.33 | 0.99× |
| `coords.batch` | 1,024 | 13.39 | 12.87 | 53.56 | 0.96× |
| `nearest.128` | 1,024 | 43.88 | 148.32 | 154.74 | 3.38× |
| `from_wkb` | 1,024 | 0.9605 | 0.9583 | 10.67 | 1.00× |
| `to_wkb` | 1,024 | 0.5875 | 0.5896 | 28.13 | 1.00× |
| `buffer` | 1,024 | 2.66 | 2.91 | 8.32 | 1.10× |
| `line_locate_point` | 1,024 | 4.70 | 4.73 | 29.36 | 1.01× |
| `from_geobuf` | 1,024 | 21.94 | 21.44 | — | 0.98× |
| `set_coordinates` | 4,096 | 16.83 | 17.27 | — | 1.03× |
| `update + encode` | 4,096 | 132.15 | 131.55 | — | 1.00× |
| `rebuild + encode` | 4,096 | 2874.67 | 2741.75 | — | 0.95× |

| Vertices | notshapely area, cold / warm |
| --- | ---: |
| 64 | 4.12× |
| 1,024 | 43.13× |
| 4,096 | 208.68× |

## Point queries and bounding box indexes

Time (µs) · [All 8 cases](extras.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `contains_xy.reset + first` | 4,096 | 26.30 | 96.66 | — | 3.68× |
| `contains_xy.per_point` | 10,000 | 0.0194 | 0.0276 | 0.0619 | 1.42× |
| `Flatbush.build` | 10,000 | 414.00 | 3703.58 | — | 8.95× |
| `Flatbush.search` | 10,000 | 0.3546 | 0.5207 | — | 1.47× |
| `Flatbush.nearest.5` | 10,000 | 0.8062 | 1.65 | — | 2.04× |
| `RBush.build` | 10,000 | 1050.83 | 4620.62 | — | 4.40× |
| `RBush.search` | 10,000 | 0.3172 | 0.6503 | — | 2.05× |
| `RBush.nearest.5` | 10,000 | 0.7438 | 2.01 | — | 2.70× |

<!-- benchmark:end -->
