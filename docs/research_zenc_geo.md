# Performance comparison of zenc-geo, rattle-geo, and notshapely

Report date: 2026-12-22.

## Executive summary

On the same M4 Pro and the same zenc-geo WKB data, notshapely's `area` is about 3.1–4.1x faster, while warm point-in-polygon is within about 1.1–1.2x. zenc-native loads WKB about 3.4–3.8x faster because it only parses single-ring Polygons and immediately releases flat arrays. Its intersection and buffer numbers are about 8–9x and 6x faster, respectively, but those benchmarks retain only an area checksum and do not return complete geometries. They are therefore not equivalent full-API targets.

The comparison also exposed a compiler-condition difference. nanobind normally appends `-Os` to the extension target after `-O3`, so the final option favors size optimization. Adding `NOMINSIZE` makes the binding target use `-O3`. In controlled reruns on the final source, WKB load and point-in-polygon for 100,000 objects improved by about 10% and 8%. Most other binding-heavy operations improved by about 5%–20%. A single centroid run was sensitive to scheduler noise, so the raw measurement is retained without extrapolating a fixed ratio. The `Polygon[] × Point[]` cache fast path remains in place.

rattle-geo's strengths are concentrated in predicates and batch relationship evaluation. Rattle and AVX2 were not available on this host, so it is treated as an algorithm-design reference.

## Sources and versions

- [Is Zen C Faster Than GEOS? Geometry in a Language That Compiles to C](https://thunderheadxpler.blogspot.com/2026/12/is-zen-c-faster-than-geos-geometry-in.html), published 2026-12-21. The article explicitly describes a synthetic hare-geo experiment rather than a production library.
- [Hare Meets GEOS: A Geometry Experiment Against Rust](https://thunderheadxpler.blogspot.com/2026/11/hare-meets-geos-geometry-experiment.html), published 2026-11-30.
- [mraad/zenc-geo](https://github.com/mraad/zenc-geo), locally fetched at commit `3e6404dea0bb4d3015e69ca97177cf4a197a690e` (2026-12-21 16:49:51 -0500).
- [mraad/rattle-geo](https://github.com/mraad/rattle-geo), locally fetched at commit `cb4d53cc8edadef69e504de30dee0493c645aae` (2026-12-21 07:43:03 -0500). This is an experimental Rattle implementation of OGC predicates, validity, and repair.
- Primary zenc-geo sources included [`README.md`](https://github.com/mraad/zenc-geo/blob/main/README.md), [`docs/benchmarks.md`](https://github.com/mraad/zenc-geo/blob/main/docs/benchmarks.md), [`native.zc`](https://github.com/mraad/zenc-geo/blob/main/native.zc), [`overlay.zc`](https://github.com/mraad/zenc-geo/blob/main/overlay.zc), [`buffer.zc`](https://github.com/mraad/zenc-geo/blob/main/buffer.zc), [`geos.zc`](https://github.com/mraad/zenc-geo/blob/main/geos.zc), and the raw CSV results.
- Primary rattle-geo sources included [`README.md`](https://github.com/mraad/rattle-geo/blob/main/README.md), [`docs/OVERVIEW.md`](https://github.com/mraad/rattle-geo/blob/main/docs/OVERVIEW.md), [`results/final.md`](https://github.com/mraad/rattle-geo/blob/main/results/final.md), [`results/phase12.md`](https://github.com/mraad/rattle-geo/blob/main/results/phase12.md), [`relate/src/engine.rt`](https://github.com/mraad/rattle-geo/blob/main/relate/src/engine.rt), [`locate/src/locator.rt`](https://github.com/mraad/rattle-geo/blob/main/locate/src/locator.rt), and [`batch/src/lib.rt`](https://github.com/mraad/rattle-geo/blob/main/batch/src/lib.rt).

## Benchmark design

The two articles generate fixed-seed star polygons with 64 vertices each and 1,000,000 test points. Every program performs two warmups and ten timed iterations, repeated for three rounds with the median of the rounds reported. All programs are single-threaded and use `rust-geos` to validate checksums. hare-geo was compared only in an Arch Linux/OrbStack VM. zenc-geo later expanded the comparison to five machines: Apple M4 Pro, Xeon 8559C, 2014 Xeon E5, Jetson Orin, and DGX Spark.

The compared implementations are `rust-geo` (pure Rust geo 0.33), `rust-geos` (geos 11.3 through GEOS 3.15.1), `zenc-geos` (Zen C calling the GEOS C API directly), and `zenc-native` (the native Zen C implementation). zenc-geo documents a `zc build --release` build that emits C and then invokes gcc or clang with default `-O3`, without LTO or `-march=native`.

### What does the checksum benchmark actually measure?

Every call in zenc-geo's `bench.zc` returns one `f64`. `area`, `centroid`, `hull`, `intersection`, and `buffer` accumulate result areas or coordinates. `pip` accumulates hit counts, and `load` returns the record count. The scalar prevents the compiler from deleting the calculation and checks that `zenc-native` and `zenc-geos` agree.

The interface does not hand result geometries to the caller. The `zenc-geos` intersection and buffer paths create GEOS results, read the area, and immediately destroy them. The native intersection path returns an area and relation through scratch storage. The native buffer path returns only area and ring count. Complete output coordinates never become caller-visible Geometry objects. WKB load also releases its parsed representation immediately.

The checksum time is real. It includes the algorithm and temporary-result construction, while omitting ownership transfer of complete geometries, output-array writes, Python object creation, and topology that a caller can inspect or use later. notshapely's `intersection` and `buffer` return complete NumPy object arrays and Mapbox geometries, so that output work must be measured separately. A fair comparison needs a checksum-kernel layer and a full-API layer rather than one ranking table.

### Fairness matrix

| Dimension | zenc-geo benchmark | notshapely benchmark | Conclusion |
|---|---|---|---|
| Input | mmap record pointers, with native limited to single-ring Polygons | the same WKB records materialized as complete Geometry objects | Same byte source, different supported scope |
| Computation | flat XY specialized kernels, with the GEOS path calling the C API directly | general C++17 Nodes, Boost.Geometry, and PolygonQuery | Kernel direction is comparable, full API cost is not |
| Output | checksum, count, or temporary result area | NumPy arrays and reusable Geometry objects | Intersection and buffer output costs are different |
| Validation | matching `zenc-geos` and `zenc-native` checksums | pytest plus Shapely/GEOS differential tests | Both validate correctness, with different coverage |
| Compilation | zenc release `-O3` | `_core` release `-O3` in this run | Main optimization level is aligned |

### Is this a hack?

The source does not show a fake timer. The GEOS path calls `GEOSWKBReader_read`, `GEOSIntersection`, and `GEOSBuffer`. The native path has independent WKB, overlay, and offset implementations, and its checksums are compared with GEOS. The project deliberately specializes the workload. Inputs are restricted to simple single-ring polygons, outputs are reduced to areas or counts, difficult degeneracies return errors, and the benchmark is not intended to be a complete geometry API.

Its results therefore answer how fast a specialized area kernel can be, rather than how fast a complete object library can be. The useful ideas are flat XY layout, `memcpy` for unaligned reads, envelope early exits, candidate-edge filtering, and per-thread scratch storage. Removing boundary semantics, holes, multi-part handling, robust predicates, or result objects would produce numbers that do not describe the notshapely API.

## Verifiable results

### Binding cost

The five-machine zenc-geo summary shows almost no overhead when GEOS is called from Zen C instead of Rust. On Linux, five of seven operations are in the `0.97x–1.01x` range. The main exceptions are the shortest `area` calls and small-N `load`. The blog describes four of seven operations as `0.99x–1.01x` on every machine. The repository implementation adds checked wrappers and thread-local error messages in [`geos.zc`](https://github.com/mraad/zenc-geo/blob/main/geos.zc), while including `geos_c.h` directly.

### Native simple operations

The Xeon 8559C table in the repository reports these single-run times for N=100,000, in milliseconds:

| Operation | rust-geo | rust-geos | zenc-geos | zenc-native |
|---|---:|---:|---:|---:|
| WKB load | 36.3 | 180 | 183 | 43.0 |
| area | 6.95 | 8.63 | 9.44 | 6.57 |
| centroid | 19.0 | 102 | 102 | 10.2 |
| convex hull | 283 | 792 | 789 | 272 |
| point in polygon | 136 | 418 | 418 | 151 |
| intersection | 4668 | 11881 | 11853 | 689 |
| buffer 0.1 | 21627 | 20713 | 20714 | 3374 |

Across machines, the repository reports native Zen C at `0.06x–0.93x` of GEOS time and about `0.43x–1.17x` of `rust-geo` time for simple operations. Intersection takes `0.15x–0.17x` of Rust `geo` time and about `0.06x` of GEOS time. The native implementation supports only simple single-ring polygons, does not use robust predicates or snapping for intersection, does not construct output geometries, and returns an error for difficult boundary cases. These numbers are not GEOS-semantic speed guarantees.

## Algorithmic differences and reliability

### WKB load

`zenc-native`'s `parse_polygon` accepts only little-endian, two-dimensional, single-exterior-ring Polygons. It maps the record, uses `memcpy` to read unaligned `f64` values, copies them into interleaved `x,y` arrays, and releases the parsed representation immediately. It does not need to handle Z, SRID, nested GeometryCollections, attributes, or Python objects.

notshapely's `WkbReader` also uses `string_view` and `memcpy`, but it retains a complete Mapbox Node. It supports both byte orders, two- and three-dimensional coordinates, SRID, all OGC geometry types, nested collections, and error policies. Batch `from_wkb` also creates a NumPy object array and a reusable geometry object for every item.

The 8.8 ms zenc-native result versus about 30.4 ms for notshapely is therefore mainly an input-subset and object-lifetime difference. We can keep the general parser and add an internal contiguous-coordinate view or a specialized batch-consumer API. The public `from_wkb` should not be restricted to single-ring WKB to chase this number.

### Point in polygon

zenc-native uses a basic crossing-number test. Its source states that boundary results may be arbitrary. It has no holes, multi-ring or multi-part support, and no boundary-inclusive mode. In a locally compiled square case, points on the bottom edge `(1,0)`, left edge `(0,1)`, and vertex `(0,0)` were all reported as `contains=True`. notshapely returns `contains=False` and `intersects=True` for these points, matching its existing API semantics.

notshapely's `PolygonQuery` performs envelope and rectangle short-circuits, then uses a Y-stripe index, robust orientation, hole filtering, and explicit boundary state. For random interior points both algorithms use the same parity rule, so zenc-native is only about 1.1–1.2x faster than the current full batch path. For boundaries, holes, non-finite coordinates, and multi-part inputs, notshapely is more complete and zenc-native is not an equivalent implementation.

There is also a cache-fairness issue. The Python benchmark warms up first, so `PolygonQuery` remains in the Geometry cache and the table measures a warm prepared workload. zenc-native has no preparation, while zenc-geos creates and destroys a prepared GEOS polygon inside each `g_pip()` call. In a one-shot cold workload, notshapely takes about 75.7 ms for N=10,000 and 200.5 ms for N=100,000, including Y-stripe construction. The batch fast path now chooses by the consecutive run length of the same polygon. One point uses a robust linear ring scan without stripes. At least two consecutive points reuse stripes. For the current ten-points-per-polygon workload, stripes remain cheaper overall after construction.

### Intersection

zenc-native's `overlay.zc` is Greiner–Hormann clipping for two simple polygons without holes. It adds envelope early exits, sweep-and-prune candidate edges sorted by minimum x, entry and exit flags, and reusable per-thread scratch storage. It returns only relation, area, and scratch rings. Degenerate contacts or crossings requiring robust predicates return `Err`.

notshapely's `intersection` uses general Boost.Geometry overlay and handles line/area cases, point contacts, empty results, duplicate points, and mixed dimensions. It returns a complete Node, merges disconnected components when required, and preserves OGC output dimensions. The gap comes from specialization, scratch allocation, general type dispatch, and complete result writing. It cannot be inferred from checksum ratios alone.

### Buffer

zenc-native's `buffer.zc` follows the GEOS default raw offset curve, with eight segments per quarter circle, and uses a winding-number filter for self-intersections. It reuses scratch storage and reports only area and ring count. The source documents ordinary floating-point arithmetic and incomplete handling of all contact cases. Some self-touching or ambiguous cases return `Err`.

notshapely's `buffer` uses Boost.Geometry for points, lines, and polygons, including cap, join, mitre, and negative-distance parameters, and returns complete polygon results. It also merges multiple components and converts them into Mapbox Nodes. zenc-native is a useful simple-ring area kernel reference, but it cannot replace a general buffer implementation.

### Joins and predicates

The new zenc-geo index join reports 0.86–2.4 seconds for 100,000 polygons and 800,800 tiles in single-threaded runs, about 28–37x faster than the GEOS join. A 48-thread run with 1,000,000 polygons and 8,008,000 tiles reports 0.65 seconds. The implementation uses flat arrays, shared scratch buffers, and thread partitioning. The blog also warns that APRIL grid filtering is 16–24% slower on that data because 94% of candidate pairs still require exact testing.

`relate/` is a native port of the JTS RelateNG rules. The repository reports zero differences on 98,000,000 random geometry pairs and GEOS/JTS test files. Its ten OGC predicates are usually `0.4x–0.6x` of GEOS time and scale across threads. That result still depends on the project's test scope and input model.

## Direct lessons for notshapely

1. **Separate algorithm differences from language and binding differences.** zenc-geo's GEOS binding adds almost no overhead. Native speed mainly comes from fewer objects, flat contiguous arrays, scratch reuse, specialized input, and weaker robustness guarantees.
2. **Do not extrapolate a simple single-ring kernel to the full API.** zenc-geo explicitly restricts holes, multipolygons, difficult boundaries, and robust predicates. notshapely's Mapbox containers, Feature attributes, error semantics, and general geometry types change the cost structure.
3. **The most useful hotspots to compare are allocation and object lifetime, WKB parsing, point-in-polygon preparation policy, and batch-join layout and threading.** [`native.zc`](https://github.com/mraad/zenc-geo/blob/main/native.zc) uses `memcpy` for unaligned f64 values, [`overlay.zc`](https://github.com/mraad/zenc-geo/blob/main/overlay.zc) reuses per-thread scratch, and [`geos.zc`](https://github.com/mraad/zenc-geo/blob/main/geos.zc) calls the GEOS C API directly.
4. **Fair comparisons need matching data, semantics, compilers, and validation.** zenc-geo documents that hare-geo used a different machine, so absolute times from the two tables cannot be compared directly. zenc-geo also uses neither LTO nor `-march=native`, while the Rust side uses fat LTO. The results therefore say more about implementation and algorithm differences than about the ceiling of Zen C itself.
5. **Reliability is the main trade-off.** The blog describes native intersection and buffer as non-production implementations with restricted inputs. Zen C has no bounds checking, and the project has documented compiler bugs during development. If notshapely adopts the layout ideas, it must preserve geometry validity, error handling, and cache invariants and separately test degeneracies, holes, multi-part geometries, and NaN/Inf inputs.

## Additional observations about rattle-geo

rattle-geo does not implement buffer, intersection, or union. It delegates those operations to GEOS and focuses on ten OGC predicates, DE-9IM, validity, repair, and batch relationship evaluation. The repository reports no differences from GEOS 3.15.1 across 1,864,772 random and fixed parity cases, with identical byte results at 1, 2, 3, 8, and 96 batch threads. The project requires x86-64 Linux and AVX2, so it cannot be run directly on this M4 Pro host.

Its Xeon 8559C single-core data uses polygons with 1,000 vertices. `area/area intersects` is 4.68 µs versus 9.82 µs for GEOS, `relate` is 21.1 µs versus 29.5 µs, and `area/point intersects` is 0.21 µs versus 1.02 µs. GEOS is faster in only five of 48 prepared-row groups, usually for small geometries or heavily crossing line segments. `results/phase12.md` reports at most about 1.5x benefit from internal parallelism for a single relationship call, so the project puts threads at the multi-pair `batch` layer.

Its implications for notshapely are:

- Apply cheap bounds, dimension, and empty-geometry short-circuits before the DE-9IM core. notshapely's current `relate()` calls `boost::geometry::relation` directly for non-empty geometries, which is the first relationship-predicate check to revisit.
- For many points or pairs against one geometry, reuse indexes and preparation instead of rebuilding them on every binary dispatch. notshapely already has `PolygonQuery` stripes and `STRtree`/`Flatbush`, and this work reuses prepared queries in the polygon-point paths of `contains` and `intersects`.
- Put threads at the batch-pair or spatial-join layer. Threading inside one polygon scan can lose its benefit to startup, reduction, and result-ordering costs.
- rattle-geo's parity results reinforce the need to test robust predicates, NaN/Inf, and invalid geometries separately. Its implementation also reproduces selected GEOS behaviors as known results and returns errors for some repair inputs, so speed tables are not sufficient.

## Local fair benchmark and implemented tuning

### Environment and method

The host is an Apple M4 Pro running macOS 27.3 arm64 with Python 3.12.10 and NumPy 2.5.5. GEOS 3.15.1 was installed with Homebrew. The zenc compiler uses commit `071746b2609c62c27a9a2039c9d14efd2927c8c5` specified by zenc-geo, built in release mode.

### Compiler options

zenc-geo's release command uses `-O3`, without LTO or `-march=native`. notshapely's CMake configuration was already `Release`, but nanobind's `nanobind_add_module` normally calls `nanobind_opt_size`, producing `-O3 ... -Os`. The later `-Os` wins under clang, so the binding and part of the hot path used size optimization.

This change adds nanobind's official `NOMINSIZE` option to `_core`. The rebuilt command line contains only `-O3`, with no change to C++17, exceptions, architecture, or Python ABI. To separate compiler effects from algorithm changes, the same source was rebuilt with `-Os` and `-O3` using the same WKB and Python script. The controlled single-run results below are in milliseconds.

| Operation | `-Os`, N=10,000 | `-O3`, N=10,000 | `-Os`, N=100,000 | `-O3`, N=100,000 |
|---|---:|---:|---:|---:|
| WKB load | 2.567 | 2.131 | 33.809 | 30.402 |
| area | 0.141 | 0.127 | 1.528 | 1.404 |
| centroid | 0.849 | 0.715 | 10.122 | 9.265 |
| convex hull | 32.647 | 29.696 | — | — |
| point in polygon | 74.132 | 67.921 | 84.397 | 77.535 |
| intersection | 361.372 | 321.354 | — | — |
| buffer | 1200.151 | 1127.004 | — | — |

The N=100,000 centroid measurement is sensitive to scheduler noise and should not be treated as a fixed gain. Most other binding-heavy operations improved by 5%–20%. The `-O3` setting remains in `CMakeLists.txt` because it is closer to zenc's release conditions and better fits this compute-heavy extension. Wheel size and startup time should still be measured separately before a release.

Both programs read the same `polys.bin` and `points.bin` generated by zenc-geo's `target/gen`. The data uses SplitMix64 seed 42, star polygons with 64 vertices, a 1000-column grid, and 1,000,000 points. zenc-geo's `run.sh 3 10 10000 100000` runs both `zenc-geos` and `zenc-native`, warms up each round, performs ten timings, takes the median of three rounds, and checks the checksums. notshapely first materializes complete geometries with `from_wkb`, then runs NumPy batch calls on the same objects.

This remains a direct implementation comparison with a clear interface difference. The zenc-geo benchmark reduces results to checksums and never returns result geometries. zenc-native accepts only single-ring polygons, does not construct complete intersection or buffer outputs, and does not provide GEOS-level robust predicates or snapping. notshapely returns complete NumPy/Mapbox geometry results and retains general geometry, attributes, missing values, and error semantics. The tables locate implementation differences rather than ranking identical APIs.

### N=10,000 on the same host

Times are in milliseconds. notshapely is the optimized current source, and the zenc columns come from the same `run.sh` round.

| Operation | notshapely | zenc-geos | zenc-native | notshapely / zenc-geos | notshapely / zenc-native |
|---|---:|---:|---:|---:|---:|
| WKB load | 2.131 | 7.476 | 0.601 | 0.29x | 3.55x |
| area | 0.127 | 0.528 | 0.464 | 0.24x | 0.27x |
| centroid | 0.715 | 4.848 | 0.635 | 0.15x | 1.13x |
| convex hull | 29.696 | 45.860 | 17.959 | 0.65x | 1.65x |
| point in polygon, warm query | 67.921 | 119.654 | 67.256 | 0.57x | 1.01x |
| intersection | 321.354 | 694.145 | 39.654 | 0.46x | 8.10x |
| buffer 0.1 | 1127.004 | 994.710 | 187.756 | 1.13x | 6.00x |

### N=100,000 on the same host

This run produced large notshapely overlay outputs, so only lightweight operations were retained. The complete zenc native/GEOS results still come from the same script run.

| Operation | notshapely | zenc-geos | zenc-native | notshapely / zenc-geos | notshapely / zenc-native |
|---|---:|---:|---:|---:|---:|
| WKB load | 30.402 | 82.527 | 8.808 | 0.37x | 3.45x |
| area | 1.404 | 6.889 | 5.879 | 0.20x | 0.24x |
| centroid | 9.265 | 49.054 | 6.817 | 0.19x | 1.36x |
| point in polygon, warm query, 1,000,000 points | 77.535 | 267.387 | 70.558 | 0.29x | 1.10x |

### Implemented notshapely optimizations

The previous profile on the same data showed that `contains(polygons, points)` and `intersects(polygons, points)` spent most of their time repeatedly converting Python object pointers to `Node` pointers and looking up the same `PolygonQuery`. The source now adds `point_predicate_apply` for the stable polygon-array × point-array shape. It reuses consecutive object identity, Node pointers, and prepared queries. Other geometry types, missing values, broadcast shapes, and scalar calls use the existing kernel.

The WKB reader also reserves final container capacity when ring and component counts are known, avoiding repeated growth for polygon rings and GeometryCollections. This keeps general WKB support. Current same-host load remains about 30 ms for N=100,000 and does not import the single-ring parser's restrictions into the public API.

The fast path counts consecutive points for the same polygon. A one-point query uses a robust ring scan without stripes. Multiple points use the existing Y-stripe cache. Query construction, boundary handling, and the one-shot scan now live in `PointPredicateCache` in `include/operations.hpp`. The binding layer retains only Python object identity, NumPy broadcasting, consecutive-run detection, and result writing. This preserves boundary, hole, non-finite-coordinate, and multi-part semantics while avoiding full index construction for one-shot workloads.

At the build level, `CMakeLists.txt` adds `NOMINSIZE` to the nanobind extension. `_core` now follows Release `-O3` instead of allowing a trailing `-Os` to override it. This changes the compiler optimization target without changing the algorithm or API.

On the same N=10,000 data in an `-Os` build, `contains` fell from about 82.4 ms to 73.0 ms, an 11% reduction. N=100,000 fell from about 91.5 ms to 83.0 ms, a 9% reduction. `intersects` fell from about 81.3 ms to 66.8 ms, an 18% reduction on the same workload. After switching to `-O3`, the complete batch results in the table fell further to 67.7 ms and 77.8 ms. The full test suite remains green.

### Direct rattle-geo and notshapely differences

rattle-geo has a narrower goal. It implements ten OGC predicates, DE-9IM, validity, repair, and batch relationship evaluation, while delegating buffer, intersection, and union to GEOS. notshapely also provides geometry construction and editing, I/O, indexes, and batch array APIs, so relationship operations are part of a general geometry-object system.

On Xeon 8559C with 1,000-vertex polygons, rattle-geo reports `area/area intersects` at 4.68 µs versus 9.82 µs for GEOS, `relate` at 21.1 µs versus 29.5 µs, and `area/point intersects` at 0.21 µs versus 1.02 µs. The project requires x86-64 Linux, AVX2, and the Rattle compiler. The pinned Rattle commit has no macOS/ARM target, so it was not forced into a simulation on this host. These values remain algorithm references and are not mixed into the M4 Pro tables.

Structurally, rattle-geo puts threads at the batch-pair layer. Internal parallelism for one relationship call provides at most about 1.5x, so the project chooses multi-pair batching. notshapely's array relationship functions still dispatch pair by pair through the general kernel, but this work covers the most common polygon-point paths. The same cache approach could later extend to `covers`, `within`, and `covered_by`, with separate validation for left/right point boundary semantics.

## Current tuning judgment

**notshapely does not need a full rewrite, but it does need workload-specific local optimization.**

1. **The polygon-array × point-array fast path is implemented.** Warm `contains` and `intersects` are close to zenc-native checksum speed while retaining complete boolean arrays and current semantics. Cold queries now choose a linear scan or stripes based on the consecutive run length.
2. **WKB still has a structural gap.** The core reader now reserves capacity for known ring and component counts. The larger gap comes from zenc-native's single-ring restriction, smaller field set, and lack of Mapbox object construction. A future internal contiguous-coordinate view may help, but the general `from_wkb` API should remain general.
3. **Overlay should be profiled next.** zenc-native's intersection and buffer are about 9x and 6x faster in checksum measurements, but they do not return geometries and omit robustness work. notshapely should focus on output allocation, scratch initialization, and batch scheduling rather than chasing checksum-kernel numbers.
4. **Large-window Flatbush search remains an index hotspot.** On this host, a 100,000-item high-coverage search is about 106 µs versus about 26 µs for geoindex-rs. Node visits, candidate counts, and result-writing time should be recorded before changing tree layout or batch output.
5. **Turn rattle-geo's predicate experience into a fixed benchmark.** Add scalar, object-array, prepared, and indexed workloads for `relate`, `intersects`, `covers`, and `contains`, and continue GEOS parity tests for holes, multipolygons, degenerate boundaries, NaN/Inf, invalid geometries, and missing-value broadcasting.

## Validation and limitations

- Full test result: **6697 passed, 13 warnings**.
- `make lint` passed ruff, ruff-format, cmake-format, and clang-format. `make package` passed, and the wheel contains `_core/__init__.pyi`, `_core/extras.pyi`, and `py.typed`.
- `make benchmark_spatial` passed all 60 spatial tests. In the `-O3` build, Flatbush 100,000-item small-window search is about 0.405 µs, high-coverage search about 106.241 µs, and a batch of 1024 small windows about 160.308 µs.
- The zenc-geo GEOS/native dual path finished locally with `all checksums agree`.
- The external projects and local experiments primarily use synthetic star polygons. Real-data holes, multipolygons, vertex-count distributions, invalid geometries, and degenerate boundaries remain uncovered.
- zenc-native and notshapely perform different output work, and zenc-geos also retains only checksums. The tables locate implementation differences rather than scoring equivalent APIs.
- rattle-geo requires x86-64 Linux, AVX2, and Rattle, so its executable was not reproduced locally. Its reported values come from the repository result files.
