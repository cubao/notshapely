# Benchmarks

Run the complete suite from the repository root on Linux or macOS with uv, CMake and a C++17 compiler.

```sh
make benchmark_docs
```

The target builds the checkout, installs comparison packages in `.venv`, runs interoperability tests and calls [benchmark_docs.py](../scripts/benchmark_docs.py). The script runs each suite, records the environment and process measurements, and replaces the marked tables in these reports. A failing benchmark leaves the previous measurements in place.

| Report | Contents | Run just this suite |
| --- | --- | --- |
| [Geometry and indexes](#geometry-batches-and-frame-updates) | Cache use, scalar and batch calls, frame updates, Flatbush and RBush | `make benchmark` |
| [Spatial indexes](spatial-indexes.md) | Rectangle builds, range queries, batch output, nearest neighbors and binary exchange with geoindex-rs and rstar-python | `make benchmark_spatial` |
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
| `area.cold` | 64 | 0.0872 | 0.0846 | — | 0.97× |
| `area.warm` | 64 | 0.0234 | 0.0234 | — | 1.00× |
| `area` | 64 | 0.0353 | 0.0352 | 0.1106 | 1.00× |
| `length` | 64 | 0.0349 | 0.0353 | 0.1144 | 1.01× |
| `bounds` | 64 | 0.0587 | 0.0583 | 0.6873 | 0.99× |
| `centroid` | 64 | 0.1035 | 0.1056 | 0.6051 | 1.02× |
| `contains` | 64 | 0.0479 | 0.0502 | 0.3767 | 1.05× |
| `feature.contains` | 64 | 0.0511 | 0.0533 | 0.9799 | 1.04× |
| `distance` | 64 | 0.0525 | 0.2776 | 0.3072 | 5.29× |
| `area.cold` | 1,024 | 0.8880 | 0.8737 | — | 0.98× |
| `area.warm` | 1,024 | 0.0241 | 0.0234 | — | 0.97× |
| `area` | 1,024 | 0.0340 | 0.0348 | 0.8407 | 1.02× |
| `length` | 1,024 | 0.0343 | 0.0350 | 0.7095 | 1.02× |
| `bounds` | 1,024 | 0.0583 | 0.0582 | 0.7501 | 1.00× |
| `centroid` | 1,024 | 0.1034 | 0.1079 | 3.72 | 1.04× |
| `contains` | 1,024 | 0.0465 | 0.0478 | 1.46 | 1.03× |
| `feature.contains` | 1,024 | 0.0487 | 0.0503 | 2.09 | 1.03× |
| `distance` | 1,024 | 0.0533 | 3.36 | 2.21 | 62.97× |
| `area.cold` | 4,096 | 3.41 | 3.38 | — | 0.99× |
| `area.warm` | 4,096 | 0.0241 | 0.0234 | — | 0.97× |
| `area` | 4,096 | 0.0344 | 0.0343 | 3.18 | 1.00× |
| `length` | 4,096 | 0.0343 | 0.0342 | 2.60 | 1.00× |
| `bounds` | 4,096 | 0.0585 | 0.0578 | 0.6944 | 0.99× |
| `centroid` | 4,096 | 0.1033 | 0.1057 | 10.70 | 1.02× |
| `contains` | 4,096 | 0.0450 | 0.0493 | 4.89 | 1.10× |
| `feature.contains` | 4,096 | 0.0463 | 0.0522 | 5.60 | 1.13× |
| `distance` | 4,096 | 0.0494 | 13.18 | 8.20 | 266.81× |
| `polygon.distance.inside.first` | 128 | 0.5410 | 1.71 | 0.5830 | 3.16× |
| `polygon.distance.inside` | 128 | 0.0982 | 0.6909 | 0.4231 | 7.04× |
| `polygon.distance.hole.first` | 128 | 0.7500 | 2.50 | 1.29 | 3.33× |
| `polygon.distance.hole` | 128 | 0.3824 | 1.56 | 1.08 | 4.07× |
| `polygon.distance.outside.first` | 128 | 0.5000 | 2.33 | 0.6250 | 4.67× |
| `polygon.distance.outside` | 128 | 0.1330 | 1.22 | 0.5124 | 9.14× |
| `polygon.distance.128` | 128 | 17.34 | 152.21 | 78.95 | 8.78× |
| `polygon.dwithin.128` | 128 | 22.08 | 155.29 | 56.22 | 7.03× |
| `polygon.distance.inside.first` | 4,096 | 6.62 | 40.00 | 8.08 | 6.04× |
| `polygon.distance.inside` | 4,096 | 0.1458 | 19.61 | 7.77 | 134.53× |
| `polygon.distance.hole.first` | 4,096 | 8.67 | 60.42 | 24.71 | 6.97× |
| `polygon.distance.hole` | 4,096 | 0.5417 | 40.03 | 24.53 | 73.90× |
| `polygon.distance.outside.first` | 4,096 | 6.75 | 53.58 | 8.12 | 7.94× |
| `polygon.distance.outside` | 4,096 | 0.1806 | 33.40 | 7.97 | 184.94× |
| `polygon.distance.128` | 4,096 | 37.79 | 3690.79 | 1640.79 | 97.66× |
| `polygon.dwithin.128` | 4,096 | 42.88 | 3692.46 | 1203.79 | 86.12× |
| `polygon.distance.inside.first` | 65,536 | 100.50 | 645.38 | 121.25 | 6.42× |
| `polygon.distance.inside` | 65,536 | 0.1719 | 316.73 | 120.94 | 1842.52× |
| `polygon.distance.hole.first` | 65,536 | 123.46 | 967.67 | 378.08 | 7.84× |
| `polygon.distance.hole` | 65,536 | 1.21 | 637.94 | 379.58 | 525.70× |
| `polygon.distance.outside.first` | 65,536 | 100.58 | 858.96 | 123.92 | 8.54× |
| `polygon.distance.outside` | 65,536 | 0.4635 | 532.48 | 122.58 | 1148.83× |
| `polygon.distance.128` | 65,536 | 96.79 | 58546.00 | 25706.46 | 604.87× |
| `polygon.dwithin.128` | 65,536 | 101.25 | 58777.96 | 18802.67 | 580.52× |
| `distance.batch` | 1,024 | 7.61 | 7.62 | 17.66 | 1.00× |
| `coords.batch` | 1,024 | 9.74 | 9.64 | 40.74 | 0.99× |
| `nearest.128` | 1,024 | 31.34 | 101.55 | 108.72 | 3.24× |
| `from_wkb` | 1,024 | 0.7167 | 0.7188 | 7.91 | 1.00× |
| `to_wkb` | 1,024 | 0.4541 | 0.4417 | 20.31 | 0.97× |
| `buffer` | 1,024 | 2.01 | 1.95 | 6.33 | 0.97× |
| `line_locate_point` | 1,024 | 3.48 | 3.49 | 21.74 | 1.00× |
| `from_geobuf` | 1,024 | 16.13 | 15.78 | — | 0.98× |
| `set_coordinates` | 4,096 | 12.46 | 14.10 | — | 1.13× |
| `update + encode` | 4,096 | 97.97 | 98.69 | — | 1.01× |
| `rebuild + encode` | 4,096 | 2132.49 | 1994.88 | — | 0.94× |

| Vertices | notshapely area, cold / warm |
| --- | ---: |
| 64 | 3.73× |
| 1,024 | 36.85× |
| 4,096 | 141.66× |

## Point queries and bounding box indexes

Time (µs) · [All 8 cases](extras.csv)

| Operation | Size | notshapely | Baseline | Shapely | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: |
| `contains_xy.reset + first` | 4,096 | 25.50 | 85.60 | — | 3.36× |
| `contains_xy.per_point` | 10,000 | 0.0151 | 0.0265 | 0.0579 | 1.75× |
| `Flatbush.build` | 10,000 | 426.75 | 3330.21 | — | 7.80× |
| `Flatbush.search` | 10,000 | 0.3567 | 0.4912 | — | 1.38× |
| `Flatbush.nearest.5` | 10,000 | 0.7368 | 1.52 | — | 2.06× |
| `RBush.build` | 10,000 | 1028.75 | 4282.54 | — | 4.16× |
| `RBush.search` | 10,000 | 0.3140 | 0.6214 | — | 1.98× |
| `RBush.nearest.5` | 10,000 | 0.6696 | 1.53 | — | 2.29× |

<!-- benchmark:end -->
