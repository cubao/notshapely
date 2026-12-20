# Planar geometry, indexes and serialization

[Run or refresh the benchmarks](benchmarks.md) · [Measurement environment](benchmarks.md#measurement-environment) · [Historical measurements](history/README.md)

[compare_gometry.py](../benchmarks/compare_gometry.py) runs each operation on the same input geometry or coordinates. The table shows the largest measured input for **every** operation. The linked CSV includes all sizes and individual process medians. Times are per Python call. A dash indicates an unmeasured operation.

## Workloads

- **Polygons and overlays.** Size counts vertices before ring closure. Scalar measurements use a regular polygon on the unit circle. The four `contains` probes are the center, a vertex, a point outside the bounds and a point inside the bounds but outside the polygon. Set operations use two overlapping squares. Topological equality is checked with Shapely.
- **Linear referencing.** `locate` and `interpolate` use a straight line, `bent` a sine curve and `jumps` a sequence of independent random positions. The `first` cases start from a fresh WKB decode outside the timer. The `second` cases exclude the first projection and include any index construction on the second call. Subsequent calls reuse the geometry. Overlapping segment bounds can cause the [projection algorithm](../src/notshapely/include/analysis.hpp) to scan the line.
- **Point arrays.** `points` includes construction. `distance` reuses the points. `points+distance` measures both. `loop` runs scalar calls in Python. `dwithin` uses a shared limit of 0.9 or limits spaced from 0 to 1. notshapely and Shapely return NumPy object arrays, while gometry uses a GeometryArray. The measurements include the work each representation requires.
- **Spatial indexes.** Uniform points use seed 42 in the unit square. The suffix in `bbox` and `query` names is the side length of a square starting at the origin. The former checks bounds and the latter tests intersection. Radial queries use radii 0.01 and 0.9. The hole query removes the central square from 0.2 to 0.8 on both axes. The disjoint query uses a fresh polygon outside the index. Independent nearest probes use seed 43. `cluster` uses four compact clusters and a remote outlier with seed 44. Queries are checked against NumPy outside the timed region.
- **Interchange.** `shared` reads identical Shapely text in each library. The other WKT and GeoJSON cases read each library's own default output, which can vary in length and precision. A leading foreign member in `ordered.from_json` selects the ordered JSON reader. For XYZ WKB the suffix `0` means big-endian and `1` means little-endian. An unsuffixed write uses the library default. See [interchange tests](../tests/test_interchange.py).
- **Polyline.** `encode` and `decode` use a straight line at precision 5. `route` uses scaled random steps at XY precision 6 and optional Z precision 2. The short and jump cases change step magnitudes. notshapely and gometry use native line objects. polyline-rs takes Python sequences. The suite checks 2D bytes against polyline-rs and verifies XYZ round trips. See [Polyline conventions](../src/notshapely/tutorial.md#google-polyline).

## Memory and snapshots

[geometry_memory.py](../benchmarks/geometry_memory.py) starts a separate process for each library and records peak resident memory after generating the input, constructing the points, building the index and reading all geometries. Each stage retains the previous objects. RSS includes the interpreter and dependencies. It cannot isolate the size of an individual object.

The snapshot uses `tree.geometries`, Shapely's `tree.geometries.copy()` or gometry's `list(tree.values())`. Each creates a separate container in input order. Shapely can share immutable geometries. notshapely returns independent mutable objects. Memory covers the first read, while the timing uses repeated reads. See the [snapshot and query tests](../tests/test_tree.py).

<!-- benchmark:begin -->

## Largest input for each operation

Time (µs) · [All 240 cases](planar-performance.csv)

| Operation | Size | notshapely | Shapely | gometry | polyline-rs |
| --- | ---: | ---: | ---: | ---: | ---: |
| `intersection` | 4 | 4.01 | 6.40 | 3.86 | — |
| `union` | 4 | 2.61 | 6.31 | 4.01 | — |
| `difference` | 4 | 2.37 | 6.21 | 3.96 | — |
| `symmetric_difference` | 4 | 8.27 | 6.52 | 4.17 | — |
| `bent.locate.first` | 65,536 | 213.29 | 688.50 | 2252.21 | — |
| `bent.locate.second` | 65,536 | 174.38 | 688.33 | 1.17 | — |
| `bent.locate` | 65,536 | 0.5745 | 689.56 | 0.9097 | — |
| `bent.interpolate` | 65,536 | 0.2047 | 445.95 | 0.2583 | — |
| `jumps.locate.first` | 65,536 | 213.21 | 1385.67 | 5942.50 | — |
| `jumps.locate.second` | 65,536 | 247.96 | 1386.46 | 3553.92 | — |
| `jumps.locate` | 65,536 | 214.00 | 1371.58 | 3534.75 | — |
| `jumps.interpolate` | 65,536 | 0.2059 | 451.66 | 0.2620 | — |
| `area` | 65,536 | 0.0394 | 49.64 | 42.68 | — |
| `length` | 65,536 | 0.0393 | 40.73 | 57.96 | — |
| `bounds` | 65,536 | 0.0635 | 0.7374 | 0.0541 | — |
| `area.first` | 65,536 | 48.79 | 49.79 | 42.92 | — |
| `length.first` | 65,536 | 52.96 | 40.79 | 57.96 | — |
| `bounds.first` | 65,536 | 22.04 | 1.04 | 22.25 | — |
| `contains.inside` | 65,536 | 0.0715 | 76.04 | 0.1786 | — |
| `contains.edge` | 65,536 | 0.0470 | 0.8734 | 0.2154 | — |
| `contains.outside` | 65,536 | 0.0419 | 0.6715 | 0.1185 | — |
| `contains.corner` | 65,536 | 0.1117 | 64.29 | 0.1422 | — |
| `from_wkb` | 65,536 | 37.56 | 430.36 | 24.59 | — |
| `to_wkb` | 65,536 | 23.96 | 1097.08 | 37.62 | — |
| `to_wkt` | 65,536 | 3553.12 | 5718.04 | 4560.62 | — |
| `from_wkt` | 65,536 | 1517.50 | 5611.25 | 1887.67 | — |
| `to_geojson` | 65,536 | 3748.29 | 12229.83 | 4502.58 | — |
| `from_geojson` | 65,536 | 6905.58 | 21806.71 | 11989.71 | — |
| `shared.from_wkt` | 65,536 | 1656.83 | 7223.58 | 1755.83 | — |
| `shared.from_geojson` | 65,536 | 6911.33 | 21713.46 | 12084.29 | — |
| `ordered.from_json` | 65,536 | 11728.08 | — | — | — |
| `locate.first` | 65,536 | 224.00 | 708.71 | 9697.62 | — |
| `locate.second` | 65,536 | 141.92 | 712.00 | 7628.83 | — |
| `locate` | 65,536 | 0.5801 | 712.50 | 7597.29 | — |
| `interpolate.first` | 65,536 | 51.67 | 410.29 | 173.62 | — |
| `interpolate` | 65,536 | 0.1807 | 412.80 | 0.2402 | — |
| `encode` | 65,536 | 223.12 | — | 514.99 | 717.77 |
| `decode` | 65,536 | 301.79 | — | 380.01 | 2356.08 |
| `loop` | 10,000 | 377.32 | 6696.29 | 1787.29 | — |
| `points` | 100,000 | 8645.29 | 7959.50 | 16305.17 | — |
| `distance` | 100,000 | 662.50 | 1663.17 | 909.67 | — |
| `points+distance` | 100,000 | 9325.62 | 9439.96 | 17206.12 | — |
| `points.bounds` | 100,000 | 431.83 | 647.65 | 244.57 | — |
| `points.is_empty` | 100,000 | 408.20 | 308.72 | 0.5552 | — |
| `dwithin.scalar` | 100,000 | 729.58 | 1892.96 | 854.62 | — |
| `dwithin.array` | 100,000 | 730.75 | 1317.67 | 2310.25 | — |
| `build` | 100,000 | 2603.79 | 10594.38 | 6626.42 | — |
| `nearest` | 100,000 | 0.6029 | 3.07 | 1.08 | — |
| `bbox.0.01` | 100,000 | 0.6304 | 1.47 | 0.2491 | — |
| `query.0.01` | 100,000 | 0.6596 | 2.11 | 0.2850 | — |
| `bbox.0.1` | 100,000 | 4.45 | 6.91 | 3.58 | — |
| `query.0.1` | 100,000 | 4.51 | 54.10 | 3.62 | — |
| `bbox.0.9` | 100,000 | 134.53 | 454.56 | 183.58 | — |
| `query.0.9` | 100,000 | 138.24 | 10490.17 | 181.71 | — |
| `nearest.128` | 100,000 | 123.17 | 159.79 | 183.80 | — |
| `query.dwithin.small` | 100,000 | 0.6380 | 3.29 | 0.7381 | — |
| `query.dwithin` | 100,000 | 210.41 | 5323.12 | 2210.12 | — |
| `query.hole` | 100,000 | 937.62 | 12822.83 | 6492.50 | — |
| `query.disjoint.first` | 100,000 | 22.04 | 1.96 | 22.58 | — |
| `tree.geometries` | 100,000 | 8580.21 | 224.09 | 18081.33 | — |
| `cluster.build` | 100,000 | 5046.42 | 10767.29 | 6686.25 | — |
| `cluster.nearest` | 100,000 | 0.6503 | 3.16 | 1.71 | — |
| `from_wkb.xyz.0` | 65,536 | 45.36 | 498.47 | 37.11 | — |
| `to_wkb.xyz.0` | 65,536 | 40.53 | 1660.04 | — | — |
| `from_wkb.xyz.1` | 65,536 | 26.46 | 474.44 | 36.22 | — |
| `to_wkb.xyz` | 65,536 | 18.97 | 1605.83 | 47.69 | — |
| `from_wkb.multipoint` | 65,536 | 409.26 | 5202.62 | 1357.08 | — |
| `to_wkb.multipoint` | 65,536 | 35.79 | 2734.21 | 291.81 | — |
| `route.encode` | 65,536 | 225.88 | — | 741.27 | 1211.33 |
| `route.decode` | 65,536 | 446.11 | — | 507.65 | 2633.92 |
| `route.encode.short` | 65,536 | 218.31 | — | 358.24 | — |
| `route.encode.jumps` | 65,536 | 876.56 | — | 1175.71 | — |
| `route.encode_xyz` | 65,536 | 302.99 | — | — | — |
| `route.decode_xyz` | 65,536 | 591.47 | — | — | — |

## Memory by stage

Peak RSS (MiB) · [All 4 cases](geometry-memory.csv)

| Operation | Size | notshapely | Shapely | gometry |
| --- | ---: | ---: | ---: | ---: |
| `Input` | 100,000 | 33.12 | 33.88 | 40.34 |
| `Points` | 100,000 | 58.09 | 54.08 | 48.39 |
| `Tree` | 100,000 | 58.72 | 65.84 | 49.02 |
| `Snapshot` | 100,000 | 83.05 | 65.84 | 82.45 |

<!-- benchmark:end -->
