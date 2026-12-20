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
- The `line_locate_point.128` and `line_interpolate_point.128` rows time 128 projections or interpolations on the same line. Size counts line vertices. Each library reads the same WKT independently. The correctness checks warm the line index before measurement. Versions 0.4.1 and 0.5.0 use 128 scalar calls and `np.fromiter` to build the result array. Version 0.6.0 and Shapely use one array call.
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
| `area.cold` | 64 | 0.0944 | 0.0918 | — | 0.97× |
| `area.warm` | 64 | 0.0234 | 0.0241 | — | 1.03× |
| `area` | 64 | 0.0365 | 0.0363 | 0.1104 | 0.99× |
| `length` | 64 | 0.0358 | 0.0357 | 0.1153 | 1.00× |
| `bounds` | 64 | 0.0591 | 0.0591 | 0.7036 | 1.00× |
| `centroid` | 64 | 0.1051 | 0.1076 | 0.6042 | 1.02× |
| `contains` | 64 | 0.0476 | 0.0487 | 0.3794 | 1.02× |
| `feature.contains` | 64 | 0.0504 | 0.0507 | 0.9824 | 1.01× |
| `distance` | 64 | 0.0535 | 0.0527 | 0.3054 | 0.99× |
| `area.cold` | 1,024 | 0.9583 | 0.9316 | — | 0.97× |
| `area.warm` | 1,024 | 0.0241 | 0.0241 | — | 1.00× |
| `area` | 1,024 | 0.0357 | 0.0353 | 0.8397 | 0.99× |
| `length` | 1,024 | 0.0354 | 0.0353 | 0.7093 | 1.00× |
| `bounds` | 1,024 | 0.0580 | 0.0588 | 0.7353 | 1.01× |
| `centroid` | 1,024 | 0.1052 | 0.1083 | 6.07 | 1.03× |
| `contains` | 1,024 | 0.0462 | 0.0460 | 1.47 | 1.00× |
| `feature.contains` | 1,024 | 0.0486 | 0.0483 | 2.06 | 0.99× |
| `distance` | 1,024 | 0.0528 | 0.0516 | 2.25 | 0.98× |
| `area.cold` | 4,096 | 3.43 | 3.53 | — | 1.03× |
| `area.warm` | 4,096 | 0.0234 | 0.0241 | — | 1.03× |
| `area` | 4,096 | 0.0343 | 0.0349 | 3.17 | 1.02× |
| `length` | 4,096 | 0.0340 | 0.0346 | 2.59 | 1.02× |
| `bounds` | 4,096 | 0.0584 | 0.0583 | 0.7576 | 1.00× |
| `centroid` | 4,096 | 0.1042 | 0.1057 | 10.76 | 1.01× |
| `contains` | 4,096 | 0.0443 | 0.0448 | 4.93 | 1.01× |
| `feature.contains` | 4,096 | 0.0510 | 0.0497 | 5.87 | 0.97× |
| `distance` | 4,096 | 0.0543 | 0.0514 | 8.22 | 0.95× |
| `polygon.distance.inside.first` | 128 | 0.5000 | 0.5000 | 0.5830 | 1.00× |
| `polygon.distance.inside` | 128 | 0.0940 | 0.0948 | 0.4196 | 1.01× |
| `polygon.distance.hole.first` | 128 | 0.7500 | 0.7500 | 1.29 | 1.00× |
| `polygon.distance.hole` | 128 | 0.3801 | 0.3616 | 1.07 | 0.95× |
| `polygon.distance.outside.first` | 128 | 0.5000 | 0.5000 | 0.6660 | 1.00× |
| `polygon.distance.outside` | 128 | 0.1337 | 0.1316 | 0.5043 | 0.98× |
| `polygon.distance.128` | 128 | 17.29 | 17.30 | 79.27 | 1.00× |
| `polygon.dwithin.128` | 128 | 21.79 | 21.95 | 56.16 | 1.01× |
| `polygon.distance.inside.first` | 4,096 | 6.92 | 6.67 | 8.12 | 0.96× |
| `polygon.distance.inside` | 4,096 | 0.1423 | 0.1458 | 7.81 | 1.02× |
| `polygon.distance.hole.first` | 4,096 | 8.96 | 8.67 | 25.04 | 0.97× |
| `polygon.distance.hole` | 4,096 | 0.5452 | 0.5417 | 24.87 | 0.99× |
| `polygon.distance.outside.first` | 4,096 | 7.04 | 6.79 | 8.21 | 0.96× |
| `polygon.distance.outside` | 4,096 | 0.1910 | 0.1875 | 7.97 | 0.98× |
| `polygon.distance.128` | 4,096 | 38.17 | 37.96 | 1635.92 | 0.99× |
| `polygon.dwithin.128` | 4,096 | 42.83 | 43.04 | 1199.83 | 1.00× |
| `polygon.distance.inside.first` | 65,536 | 104.46 | 101.29 | 121.67 | 0.97× |
| `polygon.distance.inside` | 65,536 | 0.1668 | 0.1719 | 121.59 | 1.03× |
| `polygon.distance.hole.first` | 65,536 | 126.54 | 123.75 | 378.75 | 0.98× |
| `polygon.distance.hole` | 65,536 | 1.22 | 1.20 | 381.41 | 0.98× |
| `polygon.distance.outside.first` | 65,536 | 103.75 | 102.25 | 123.04 | 0.99× |
| `polygon.distance.outside` | 65,536 | 0.4688 | 0.4635 | 122.70 | 0.99× |
| `polygon.distance.128` | 65,536 | 97.33 | 95.46 | 26177.83 | 0.98× |
| `polygon.dwithin.128` | 65,536 | 103.25 | 102.67 | 18907.71 | 0.99× |
| `LineString.array` | 8 | 0.3625 | 2.52 | 1.72 | 6.96× |
| `LinearRing.array` | 8 | 0.3583 | 2.73 | 1.74 | 7.63× |
| `MultiPoint.array` | 8 | 0.3677 | 2.53 | 4.87 | 6.87× |
| `Polygon.array` | 8 | 0.3948 | 3.49 | 3.51 | 8.85× |
| `LineString.array` | 4,096 | 3.70 | 1035.16 | 11.20 | 280.08× |
| `LinearRing.array` | 4,096 | 3.77 | 1033.86 | 33.19 | 274.40× |
| `MultiPoint.array` | 4,096 | 3.79 | 1021.52 | 488.16 | 269.56× |
| `Polygon.array` | 4,096 | 3.75 | 1272.00 | 38.07 | 339.01× |
| `line_locate_point.128` | 1,024 | 17.65 | 23.46 | 1480.05 | 1.33× |
| `line_interpolate_point.128` | 1,024 | 14.73 | 25.40 | 583.02 | 1.72× |
| `distance.batch` | 1,024 | 8.13 | 8.44 | 17.57 | 1.04× |
| `coords.batch` | 1,024 | 9.53 | 9.74 | 40.03 | 1.02× |
| `nearest.128` | 1,024 | 31.38 | 32.31 | 110.35 | 1.03× |
| `from_wkb` | 1,024 | 0.7229 | 0.7188 | 8.11 | 0.99× |
| `to_wkb` | 1,024 | 0.4396 | 0.4416 | 20.61 | 1.00× |
| `buffer` | 1,024 | 1.98 | 1.98 | 6.40 | 1.00× |
| `line_locate_point` | 1,024 | 3.50 | 3.52 | 21.98 | 1.00× |
| `from_geobuf` | 1,024 | 18.51 | 16.44 | — | 0.89× |
| `set_coordinates` | 4,096 | 12.45 | 12.67 | — | 1.02× |
| `update + encode` | 4,096 | 97.59 | 98.60 | — | 1.01× |
| `rebuild + encode` | 4,096 | 801.53 | 1993.82 | — | 2.49× |

| Vertices | notshapely area, cold / warm |
| --- | ---: |
| 64 | 4.03× |
| 1,024 | 39.76× |
| 4,096 | 146.79× |

## Point queries and bounding box indexes

Time (µs) · [All 8 cases](extras.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `contains_xy.reset + first` | 4,096 | 25.63 | 25.32 | — | 0.99× |
| `contains_xy.per_point` | 10,000 | 0.0170 | 0.0191 | 0.0573 | 1.12× |
| `Flatbush.build` | 10,000 | 398.71 | 404.50 | — | 1.01× |
| `Flatbush.search` | 10,000 | 0.3448 | 0.3487 | — | 1.01× |
| `Flatbush.nearest.5` | 10,000 | 0.7776 | 0.7538 | — | 0.97× |
| `RBush.build` | 10,000 | 986.38 | 1001.75 | — | 1.02× |
| `RBush.search` | 10,000 | 0.3037 | 0.3121 | — | 1.03× |
| `RBush.nearest.5` | 10,000 | 0.7263 | 0.7089 | — | 0.98× |

<!-- benchmark:end -->
