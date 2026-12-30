# Benchmark archive

The files and revision links here preserve earlier measurements. The [report generator](../../scripts/benchmark_docs.py) writes the [current reports](../benchmarks.md) separately.

| Run | Data | Context |
| --- | --- | --- |
| 0.2.0 | [Initial comparison](../gometry-results.csv) | [API correspondence and methodology](../gometry-comparison.md) |
| Planar changes | [Paired timings](../gometry-optimization.csv) | [Builds and implementation notes](../gometry-optimization.md) |
| 0.3.0 | [Three builds](../gometry-0.3.0.csv) | [Parser, geometry and Polyline measurements](../gometry-0.3.0.md) |
| 0.4.0 | [Point indexes, planar operations and I/O](planar-performance-0.4.0.csv) | Baseline `01a5ea6` |
| 0.4.0 | [Line windows and projection](line-performance-0.4.0.csv) | Baseline `0aef0e5`, which already included the point index and I/O changes |
| 0.4.0 | [Coordinate transforms](coordinate-transforms-0.4.0.csv) | Local ENU against fast-crossing, GCJ-02 against pybind11-coordtransform |
| 0.5.0 | [Raw data from seven processes](https://github.com/cubao/notshapely/tree/fd4faaf30363fb74ef5b4e6c99bd68313a35c65f/docs) | [Results against 0.4.1](https://github.com/cubao/notshapely/blob/fd4faaf30363fb74ef5b4e6c99bd68313a35c65f/docs/benchmarks.md), baseline `ca7eda1` |
| 0.6.0 | [Raw data from seven processes](https://github.com/cubao/notshapely/tree/1e1d0c6f799bbb31c280d1fe6a9df597e0bacc8b/docs) | [Results against 0.5.0](https://github.com/cubao/notshapely/blob/1e1d0c6f799bbb31c280d1fe6a9df597e0bacc8b/docs/benchmarks.md), baseline `fd4faaf` |
| 0.7.0 | [Python, WebAssembly and Geobuf index builds](#070-results) | 15 paired processes for the main suite and seven for each standalone benchmark, baseline `ecee9db` |

The timing CSV files preserve the original measurements. [Peak memory](peak-memory.csv) and [0.4.0 transform errors](coordinate-accuracy-0.4.0.csv) were transcribed at the precision available in the earlier reports. Each memory reading includes the interpreter, libraries and retained objects for 100,000 points. Blank cells indicate unmeasured stages.

## 0.4.0 method

The host was an Apple M3 with macOS 27.3 arm64, CPython 3.12.10 and NumPy 2.5.5. The geometry comparisons used Shapely 2.2.0, gometry 4.0.0, polyline-rs 3.0.2 and fast-crossing 0.2.1 where applicable. The GCJ-02 reference was pybind11-coordtransform 0.1.3.

Each process measured seven rounds. Times are medians of three process medians in microseconds per call. For paired runs the first build alternated across comparisons. `speedup` is the earlier build's median divided by the later build's median in the same run. Each baseline belongs to its own experiment. The unpaired transform measurements use reference libraries for the matching operations.

## Implementation notes for 0.4.0

- [Point blocks](../../src/notshapely/include/point_blocks.hpp) group points by Hilbert keys, with local reordering when many keys coincide. Filtering uses the original double-precision coordinates. Suitable homogeneous point inputs can use a compact snapshot. Empty values, features and mixed geometries use individual entries. Dense matches use a bitmap to restore input order.
- [Polygon queries](../../src/notshapely/include/polygon_query.hpp) handle axis-aligned rings and hole boundaries. Radius queries accept whole blocks only when the farthest corner is inside with a margin. [Nearest queries](../../src/notshapely/include/strtree.hpp) allow for rounding when pruning distance ties.
- [Geometry bounds](../../src/notshapely/include/operations.hpp) reduce long coordinate sequences in sections and combine extrema in input order to preserve the sign of the first zero. [WKB](../../src/notshapely/include/interchange.hpp) uses pre-sized output and direct MultiPoint arrays. [GeoJSON](../../src/notshapely/include/geojson_io.hpp) uses floating-point `std::to_chars` when available and preserves foreign members in order.
- Long line queries can reuse bounds for groups of consecutive segments. Clipping joins contiguous candidate groups in input order and preserves separate entry and exit intervals. See [window tests](../../tests/test_line_windows.py) and [linear referencing tests](../../tests/test_analysis.py).

## 0.7.0 results

These runs compare 0.6.3 (`ecee9db`) with 0.7.0 (`76caa33`) on an Apple M3 running macOS 27.3 arm64. The builds took turns running first. Both builds ran the same benchmark scripts and correctness checks.

### Python geometry operations

The [main suite](../benchmarks.md) covered 491 timing cases and four memory measurements. The first seven pairs showed variable load in the planar and spatial suites. We kept every measurement and added eight pairs across all suites. Times below are medians over 15 processes per build, in microseconds per call.

| Workload | 0.6.3 (µs) | 0.7.0 (µs) | Baseline / current |
| --- | ---: | ---: | ---: |
| Distance from one segment to an indexed 4,096-vertex line | 52.57 | 1.15 | 45.66× |
| Encode 128 XYZ lines as coordinates and offsets | 414.46 | 11.08 | 37.39× |
| Decode the same 4,096 coordinates | 454.66 | 22.25 | 20.44× |
| Snapshot a 4,096-row geometry view | 17.04 | 1.77 | 9.62× |
| Test emptiness of 16,384 broadcast polygon slots | 273.25 | 40.41 | 6.76× |
| Read bounds of 16,384 reversed points | 83.02 | 49.78 | 1.67× |
| Compute area for 16,384 distinct points | 54.08 | 58.17 | 0.93× |
| Compute length for 16,384 distinct points | 53.94 | 58.05 | 0.93× |

The [array implementation](../architecture.md#following-an-array-call) avoids flattening reversed and broadcast inputs and can reuse a repeated geometry. Contiguous arrays of distinct points get little benefit from either change. The last two rows were slower in all 15 pairs, by about four microseconds per call at the median. All points have zero area and length, so these calls mainly measure loop overhead. Ratios use unrounded medians.

Two cached point-to-polygon distance cases also took longer in every pair. For a point outside a polygon with 65,536 outer edges, the median rose from 0.4375 to 0.4740 µs. For a point inside a hole in a polygon with 4,096 outer edges, it rose from 0.5070 to 0.5486 µs. See the [geometry timings](../geometry.csv) and [distance accuracy notes](../line-performance.md).

The [planar suite](../planar-performance.md) showed larger variation. For example, reading `STRtree.geometries` for 100,000 points took 6.72–60.38 ms across the 0.6.3 processes and 6.52–29.01 ms across the 0.7.0 processes. The ranges overlap substantially. Treat the ratio for this allocation-heavy snapshot as an observation from this run. The [Flatbush batch search](../spatial-indexes.csv) with 1,024 small windows on 100,000 entries rose from 179.13 to 198.27 µs at the median. The new build was faster in six pairs and slower in nine.

The two standalone benchmarks below report medians from seven paired processes per build.

### WebAssembly transfers

[Process results](wasm-transfers-0.7.0.csv) are in microseconds per call. The [transfer benchmark](../../benchmarks/wasm/transfer.py) uses a 4,096-row XYZ LineString. Both modules were built with Emscripten 6.0.13 and run under Node.js 26.13.0. The timings include the copy across the JavaScript boundary. Each process takes the median of seven rounds of five calls.

| Operation | 0.6.3 (µs) | 0.7.0 (µs) | Baseline / current |
| --- | ---: | ---: | ---: |
| `toWKB` | 12,962.97 | 34.90 | 371.43× |
| `readWKB` | 13,669.95 | 13.99 | 977.12× |
| `toMsgpack` | 10,117.32 | 1,784.53 | 5.67× |
| `fromMsgpack` | 12,536.79 | 1,921.52 | 6.52× |
| `toGeobuf` | 3,129.30 | 74.23 | 42.16× |
| `fromGeobuf` | 3,601.52 | 222.43 | 16.19× |
| `snapshot` | 94.52 | 13.51 | 7.00× |
| `setCoordinates` | 3,672.84 | 34.70 | 105.85× |

The WKB record here contains 98,313 bytes. For `readWKB`, 0.6.3 fetched each byte through Embind. The [0.7.0 binding](../../src/notshapely/wasm.cpp) copies the typed array in one operation. This comparison includes JavaScript transfer overhead, so the ratio applies to this payload and runtime. Native Python WKB timings appear in the [geometry results](../benchmarks.md#geometry-batches-and-frame-updates).

Run `make npm` in each checkout. Use the same 0.7.0 copy of `benchmarks/wasm/transfer.py` at that path in each checkout, then run `python3 benchmarks/wasm/transfer.py`. The script resolves the built npm module relative to its own path.

### Geobuf index builds

[Process results](geobuf-index-0.7.0.csv) cover 100,000 features with XYZ LineStrings and nested properties on CPython 3.12.10. The [index benchmark](../../benchmarks/geobuf_memory.py) reports the median time of five builds and the increase in peak resident memory over the process high-water mark before building. File and memory builds run in separate processes. For the memory case, the source bytes are already resident.

| Input | 0.6.3 (ms) | 0.7.0 (ms) | 0.6.3 peak increase (MiB) | 0.7.0 peak increase (MiB) |
| --- | ---: | ---: | ---: | ---: |
| File | 167.51 | 140.80 | 123.31 | 23.81 |
| Memory | 144.32 | 136.35 | 111.27 | 21.70 |

The [index builder](../../src/notshapely/include/geobuf/index.hpp) now decodes one feature at a time. It still retains offsets, bounding boxes and index data, so peak memory depends on the number of features and the size of the largest feature.

Run `benchmarks/geobuf_memory.py` from 0.7.0 with each environment's Python interpreter. It verifies byte-for-byte equality between file and memory indexes and reads the last feature through the mapped index.
