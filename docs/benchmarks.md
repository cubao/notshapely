# Benchmarks

Run the complete suite from the repository root on Linux or macOS with uv, CMake and a C++17 compiler.

```sh
make benchmark_docs
```

The target builds the checkout, installs comparison packages in `.venv`, runs interoperability tests and calls [benchmark_docs.py](../scripts/benchmark_docs.py). The script runs each suite, records the environment and process measurements, and replaces the marked tables in these reports. A failing benchmark leaves the previous measurements in place.

| Report | Contents | Run just this suite |
| --- | --- | --- |
| [Geometry and indexes](#geometry-batches-and-frame-updates) | Cache use, scalar and batch calls, frame updates, Flatbush and RBush | `make benchmark` |
| [Planar geometry](planar-performance.md) | Point indexes, overlays, linear referencing, I/O, Polyline and memory | `make benchmark_gometry` |
| [Line queries](line-performance.md) | Bounding boxes, exact intersections, clipping and projection | `make benchmark_fast_crossing` |
| [Coordinate transforms](coordinate-transforms.md) | ENU and GCJ-02 time and numerical error | `make benchmark_transforms` |

Individual targets print measurements without editing documentation. Set `FAST_CROSSING=/path/to/wheel.whl` to supply a local fast-crossing build of the required version.

## Comparing two builds

To include a baseline, pass the Python executable from an environment with the earlier notshapely build. Use matching Python and comparison package versions. Both interpreters run the scripts from this checkout on the same machine. The baseline must support the operations under test.

```sh
make benchmark_docs BASELINE=/path/to/previous/venv/bin/python
```

The script alternates which build runs first. Reference library measurements come from the current build's processes. **Baseline / current** divides the two medians before display rounding. A ratio above one means the current measurement is lower. The accuracy checks always use the current build. Omit `BASELINE` for a fresh report without a previous build.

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
- In [extras.py](../benchmarks/extras.py), the reset case includes invalidating a polygon's cache. Its size counts edges. The other rows count input points. Batched containment is timed per point. Index builds are timed per tree, searches and nearest-neighbor queries per request.

## Historical measurements

The archive preserves the [initial comparison](gometry-comparison.md), [paired planar comparison](gometry-optimization.md), [0.3.0 results](gometry-0.3.0.md) and [0.4.0 measurements](history/README.md). These runs used different revisions and workloads. Regeneration leaves the archive unchanged.

<!-- benchmark:begin -->

## Measurement environment

| Setting | Value |
| --- | ---: |
| Python | 3.12.10 |
| numpy | 2.5.5 |
| mpmath | 1.3.0 |
| notshapely | 0.4.1 |
| shapely | 2.2.0 |
| gometry | 4.0.0 |
| polyline-rs | 3.0.2 |
| fast-crossing | 0.2.1 |
| pybind11-coordtransform | 0.1.3 |
| System | macOS 27.3 (arm64) |
| Processes per case | 3 |
| CPU | Apple M3 |

## Geometry, batches and frame updates

Time (µs) · [All 38 cases](geometry.csv)

| Operation | Size | notshapely | Shapely |
| --- | ---: | ---: | ---: |
| `area.cold` | 64 | 0.0840 | — |
| `area.warm` | 64 | 0.0234 | — |
| `area` | 64 | 0.0355 | 0.1098 |
| `length` | 64 | 0.0354 | 0.1130 |
| `bounds` | 64 | 0.0599 | 0.6838 |
| `centroid` | 64 | 0.1047 | 0.6075 |
| `contains` | 64 | 0.0501 | 0.3749 |
| `feature.contains` | 64 | 0.0532 | 0.9899 |
| `distance` | 64 | 0.2775 | 0.3108 |
| `area.cold` | 1,024 | 0.8483 | — |
| `area.warm` | 1,024 | 0.0234 | — |
| `area` | 1,024 | 0.0348 | 0.8315 |
| `length` | 1,024 | 0.0351 | 0.7067 |
| `bounds` | 1,024 | 0.0589 | 0.7153 |
| `centroid` | 1,024 | 0.1057 | 6.08 |
| `contains` | 1,024 | 0.0479 | 1.45 |
| `feature.contains` | 1,024 | 0.0513 | 2.05 |
| `distance` | 1,024 | 3.34 | 2.20 |
| `area.cold` | 4,096 | 3.37 | — |
| `area.warm` | 4,096 | 0.0228 | — |
| `area` | 4,096 | 0.0348 | 3.18 |
| `length` | 4,096 | 0.0357 | 2.60 |
| `bounds` | 4,096 | 0.0578 | 0.7090 |
| `centroid` | 4,096 | 0.1074 | 20.61 |
| `contains` | 4,096 | 0.0494 | 4.86 |
| `feature.contains` | 4,096 | 0.0532 | 5.58 |
| `distance` | 4,096 | 13.15 | 8.18 |
| `distance.batch` | 1,024 | 7.55 | 17.44 |
| `coords.batch` | 1,024 | 10.34 | 42.06 |
| `nearest.128` | 1,024 | 102.77 | 110.47 |
| `from_wkb` | 1,024 | 0.7166 | 7.91 |
| `to_wkb` | 1,024 | 0.4417 | 20.81 |
| `buffer` | 1,024 | 1.89 | 6.20 |
| `line_locate_point` | 1,024 | 3.49 | 21.86 |
| `from_geobuf` | 1,024 | 15.69 | — |
| `set_coordinates` | 4,096 | 12.70 | — |
| `update + encode` | 4,096 | 99.21 | — |
| `rebuild + encode` | 4,096 | 1975.55 | — |

| Vertices | notshapely area, cold / warm |
| --- | ---: |
| 64 | 3.59× |
| 1,024 | 36.25× |
| 4,096 | 147.88× |

## Point queries and bounding box indexes

Time (µs) · [All 8 cases](extras.csv)

| Operation | Size | notshapely | Shapely |
| --- | ---: | ---: | ---: |
| `contains_xy.reset + first` | 4,096 | 84.03 | — |
| `contains_xy.per_point` | 10,000 | 0.0248 | 0.0577 |
| `Flatbush.build` | 10,000 | 3327.33 | — |
| `Flatbush.search` | 10,000 | 0.4825 | — |
| `Flatbush.nearest.5` | 10,000 | 1.53 | — |
| `RBush.build` | 10,000 | 4272.21 | — |
| `RBush.search` | 10,000 | 0.6620 | — |
| `RBush.nearest.5` | 10,000 | 1.53 | — |

<!-- benchmark:end -->
