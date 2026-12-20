# Benchmark archive

The files here preserve earlier measurements. The [report generator](../../scripts/benchmark_docs.py) writes the [current reports](../benchmarks.md) separately.

| Run | Data | Context |
| --- | --- | --- |
| 0.2.0 | [Initial comparison](../gometry-results.csv) | [API correspondence and methodology](../gometry-comparison.md) |
| Planar changes | [Paired timings](../gometry-optimization.csv) | [Builds and implementation notes](../gometry-optimization.md) |
| 0.3.0 | [Three builds](../gometry-0.3.0.csv) | [Parser, geometry and Polyline measurements](../gometry-0.3.0.md) |
| 0.4.0 | [Point indexes, planar operations and I/O](planar-performance-0.4.0.csv) | Baseline `01a5ea6` |
| 0.4.0 | [Line windows and projection](line-performance-0.4.0.csv) | Baseline `0aef0e5`, which already included the point index and I/O changes |
| 0.4.0 | [Coordinate transforms](coordinate-transforms-0.4.0.csv) | Local ENU against fast-crossing, GCJ-02 against pybind11-coordtransform |

The timing CSV files preserve the original measurements. [Peak memory](peak-memory.csv) and [0.4.0 transform errors](coordinate-accuracy-0.4.0.csv) were transcribed at the precision available in the earlier reports. Each memory reading includes the interpreter, libraries and retained objects for 100,000 points. Blank cells indicate unmeasured stages.

## 0.4.0 method

The host was an Apple M3 with macOS 27.3 arm64, CPython 3.12.10 and NumPy 2.5.5. The geometry comparisons used Shapely 2.2.0, gometry 4.0.0, polyline-rs 3.0.2 and fast-crossing 0.2.1 where applicable. The GCJ-02 reference was pybind11-coordtransform 0.1.3.

Each process measured seven rounds. Times are medians of three process medians in microseconds per call. For paired runs the first build alternated across comparisons. `speedup` is the earlier build's median divided by the later build's median in the same run. Each baseline belongs to its own experiment. The unpaired transform measurements use reference libraries for the matching operations.

## Implementation notes for 0.4.0

- [Point blocks](../../src/notshapely/include/point_blocks.hpp) group points by Hilbert keys, with local reordering when many keys coincide. Filtering uses the original double-precision coordinates. Suitable homogeneous point inputs can use a compact snapshot. Empty values, features and mixed geometries use individual entries. Dense matches use a bitmap to restore input order.
- [Polygon queries](../../src/notshapely/include/polygon_query.hpp) handle axis-aligned rings and hole boundaries. Radius queries accept whole blocks only when the farthest corner is inside with a margin. [Nearest queries](../../src/notshapely/include/strtree.hpp) allow for rounding when pruning distance ties.
- [Geometry bounds](../../src/notshapely/include/operations.hpp) reduce long coordinate sequences in sections and combine extrema in input order to preserve the sign of the first zero. [WKB](../../src/notshapely/include/interchange.hpp) uses pre-sized output and direct MultiPoint arrays. [GeoJSON](../../src/notshapely/include/geojson_io.hpp) uses floating-point `std::to_chars` when available and preserves foreign members in order.
- Long line queries can reuse bounds for groups of consecutive segments. Clipping joins contiguous candidate groups in input order and preserves separate entry and exit intervals. See [window tests](../../tests/test_line_windows.py) and [linear referencing tests](../../tests/test_analysis.py).
