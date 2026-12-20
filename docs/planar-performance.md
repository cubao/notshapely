# Planar geometry, indexes and serialization

[Run or refresh the benchmarks](benchmarks.md) · [Measurement environment](benchmarks.md#measurement-environment) · [Historical measurements](history/README.md)

[compare_gometry.py](../benchmarks/compare_gometry.py) runs each operation on the same input geometry or coordinates. The table shows the largest measured input for **every** operation. The linked CSV includes all sizes and individual process medians. Times are per Python call. A dash indicates an unmeasured operation.

## Workloads

- **Polygons and overlays.** Size counts vertices before ring closure. Scalar measurements use a regular polygon on the unit circle. The four `contains` probes are the center, a vertex, a point outside the bounds and a point inside the bounds but outside the polygon. Set operations use two overlapping squares. Topological equality is checked with Shapely.
- **Linear referencing.** `locate` and `interpolate` use a straight line, `bent` a sine curve and `jumps` a sequence of independent random positions. The `first` cases start from a fresh WKB decode outside the timer. The `second` cases exclude the first projection and include any index construction on the second call. Subsequent calls reuse the geometry. Overlapping segment bounds can cause the [projection algorithm](../src/notshapely/include/analysis.hpp) to scan the line.
- **Point arrays.** `points` includes construction. `distance` reuses the points. `points+distance` measures both. `loop` runs scalar calls in Python. `dwithin` uses a shared limit of 0.9 or limits spaced from 0 to 1. notshapely and Shapely return NumPy object arrays, while gometry uses a GeometryArray. The measurements include the work each representation requires.
- **Spatial indexes.** Uniform points use seed 42 in the unit square. The suffix in `bbox` and `query` names is the side length of a square starting at the origin. The former checks bounds and the latter tests intersection. Radial queries use radii 0.01 and 0.9. The hole query removes the central square from 0.2 to 0.8 on both axes. The triangle keeps points below the diagonal from (0, 1) to (1, 0). The concave query removes a notch of width 0.2 from the top of the square down to Y = 0.3. For small polygons, STRtree can classify an entire group of points when no boundary crosses the group's bounds. The disjoint query uses a fresh polygon outside the index. Independent nearest probes use seed 43. `cluster` uses four compact clusters and a remote outlier with seed 44. Queries are checked against NumPy outside the timed region.
- **Interchange.** `shared` reads identical Shapely text in each library. The other WKT and GeoJSON cases read each library's own default output, which can vary in length and precision. A leading foreign member in `ordered.from_json` selects the ordered JSON reader. For XYZ WKB the suffix `0` means big-endian and `1` means little-endian. An unsuffixed write uses the library default. See [interchange tests](../tests/test_interchange.py).
- **Polyline.** `encode` and `decode` use a straight line at precision 5. `route` uses scaled random steps at XY precision 6 and optional Z precision 2. The short and jump cases change step magnitudes. notshapely and gometry use native line objects. polyline-rs takes Python sequences. The suite checks 2D bytes against polyline-rs and verifies XYZ round trips. See [Polyline conventions](../src/notshapely/tutorial.md#google-polyline).

## Point indexes

For at least 256 plain points with finite XY and a common dimension, [PointBlocks](../src/notshapely/include/point_blocks.hpp) can group neighboring points in Hilbert order. The `node_capacity` argument limits the number of points per leaf. The [same hierarchy](../src/notshapely/include/line_index.hpp) used for consecutive segments groups up to eight adjacent boxes under each parent. A nearest search visits the closest child first and uses its hits to skip more distant boxes. Final distances use the original coordinates. An index with mixed geometry types or per-object metadata retains individual geometries.

`nearest.bounded.128` requests IDs and distances for the same 128 probes as `nearest.128`. Its cutoff is 0.45 divided by the square root of the number of indexed points. The data include both hits and misses at each size. gometry returns a list array and distances. The check converts its list array to pairs outside the timer.

## Memory and snapshots

[geometry_memory.py](../benchmarks/geometry_memory.py) starts a separate process for each library and records peak resident memory after generating the input, constructing the points, building the index and reading all geometries. Each stage retains the previous objects. RSS includes the interpreter and dependencies. It cannot isolate the size of an individual object.

The snapshot uses `tree.geometries`, Shapely's `tree.geometries.copy()` or gometry's `list(tree.values())`. Each creates a separate container in input order. Shapely can share immutable geometries. notshapely returns independent mutable objects. Memory covers the first read, while the timing uses repeated reads. See the [snapshot and query tests](../tests/test_tree.py).

<!-- benchmark:begin -->

## Largest input for each operation

Time (µs) · [All 249 cases](planar-performance.csv)

| Operation | Size | notshapely | Baseline | Shapely | gometry | polyline-rs | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `intersection` | 4 | 4.12 | 4.05 | 6.52 | 3.92 | — | 0.98× |
| `union` | 4 | 2.75 | 2.63 | 6.39 | 4.10 | — | 0.95× |
| `difference` | 4 | 2.52 | 2.42 | 6.35 | 3.99 | — | 0.96× |
| `symmetric_difference` | 4 | 8.41 | 8.25 | 6.60 | 4.21 | — | 0.98× |
| `bent.locate.first` | 65,536 | 219.00 | 213.83 | 689.75 | 2267.46 | — | 0.98× |
| `bent.locate.second` | 65,536 | 99.58 | 103.46 | 690.33 | 1.17 | — | 1.04× |
| `bent.locate` | 65,536 | 0.1963 | 0.1983 | 697.83 | 0.9117 | — | 1.01× |
| `bent.interpolate` | 65,536 | 0.1929 | 0.2033 | 461.42 | 0.2643 | — | 1.05× |
| `jumps.locate.first` | 65,536 | 214.04 | 212.88 | 1402.88 | 5956.21 | — | 0.99× |
| `jumps.locate.second` | 65,536 | 246.50 | 245.79 | 1413.79 | 3582.79 | — | 1.00× |
| `jumps.locate` | 65,536 | 215.62 | 215.18 | 1426.17 | 3549.92 | — | 1.00× |
| `jumps.interpolate` | 65,536 | 0.2045 | 0.2096 | 468.38 | 0.2683 | — | 1.02× |
| `area` | 65,536 | 0.0392 | 0.0400 | 50.53 | 42.81 | — | 1.02× |
| `length` | 65,536 | 0.0390 | 0.0391 | 40.62 | 58.61 | — | 1.00× |
| `bounds` | 65,536 | 0.0619 | 0.0623 | 0.7431 | 0.0551 | — | 1.01× |
| `area.first` | 65,536 | 48.79 | 48.79 | 50.67 | 44.21 | — | 1.00× |
| `length.first` | 65,536 | 48.75 | 48.67 | 40.71 | 60.29 | — | 1.00× |
| `bounds.first` | 65,536 | 25.29 | 22.71 | 1.25 | 23.17 | — | 0.90× |
| `contains.inside` | 65,536 | 0.0516 | 0.0526 | 76.54 | 0.1786 | — | 1.02× |
| `contains.edge` | 65,536 | 0.0474 | 0.0480 | 0.8824 | 0.2233 | — | 1.01× |
| `contains.outside` | 65,536 | 0.0426 | 0.0433 | 0.6659 | 0.1217 | — | 1.02× |
| `contains.corner` | 65,536 | 0.0564 | 0.0567 | 65.47 | 0.1438 | — | 1.01× |
| `from_wkb` | 65,536 | 38.86 | 38.17 | 438.40 | 24.65 | — | 0.98× |
| `to_wkb` | 65,536 | 24.81 | 24.67 | 1102.33 | 38.27 | — | 0.99× |
| `to_wkt` | 65,536 | 3570.54 | 3621.17 | 5709.04 | 4636.88 | — | 1.01× |
| `from_wkt` | 65,536 | 1581.96 | 1521.71 | 5528.17 | 1903.75 | — | 0.96× |
| `to_geojson` | 65,536 | 3795.58 | 3802.12 | 12180.17 | 4605.33 | — | 1.00× |
| `from_geojson` | 65,536 | 6902.67 | 7030.88 | 22112.00 | 12152.83 | — | 1.02× |
| `shared.from_wkt` | 65,536 | 1670.92 | 1673.38 | 7321.83 | 1760.46 | — | 1.00× |
| `shared.from_geojson` | 65,536 | 6840.17 | 7049.54 | 21922.29 | 12189.08 | — | 1.03× |
| `ordered.from_json` | 65,536 | 11832.33 | 11993.29 | — | — | — | 1.01× |
| `locate.first` | 65,536 | 229.54 | 228.17 | 718.42 | 9717.67 | — | 0.99× |
| `locate.second` | 65,536 | 99.67 | 96.62 | 715.83 | 7636.21 | — | 0.97× |
| `locate` | 65,536 | 0.1991 | 0.1998 | 739.69 | 7622.50 | — | 1.00× |
| `interpolate.first` | 65,536 | 52.96 | 52.58 | 436.21 | 174.58 | — | 0.99× |
| `interpolate` | 65,536 | 0.1869 | 0.2008 | 455.93 | 0.2430 | — | 1.07× |
| `encode` | 65,536 | 224.84 | 225.43 | — | 518.57 | 717.50 | 1.00× |
| `decode` | 65,536 | 308.69 | 298.81 | — | 381.89 | 2553.04 | 0.97× |
| `loop` | 10,000 | 375.48 | 385.11 | 6854.17 | 1810.92 | — | 1.03× |
| `points` | 100,000 | 9147.83 | 11849.88 | 7886.75 | 15931.21 | — | 1.30× |
| `distance` | 100,000 | 636.60 | 670.96 | 1675.29 | 913.25 | — | 1.05× |
| `points+distance` | 100,000 | 11405.29 | 10436.25 | 9445.08 | 17347.83 | — | 0.92× |
| `points.bounds` | 100,000 | 428.65 | 437.40 | 664.03 | 245.99 | — | 1.02× |
| `points.is_empty` | 100,000 | 425.06 | 413.68 | 332.28 | 0.6085 | — | 0.97× |
| `dwithin.scalar` | 100,000 | 739.35 | 736.69 | 1940.54 | 863.27 | — | 1.00× |
| `dwithin.array` | 100,000 | 728.71 | 742.92 | 1347.33 | 2393.29 | — | 1.02× |
| `build` | 100,000 | 2074.58 | 2170.75 | 10747.08 | 6925.21 | — | 1.05× |
| `nearest` | 100,000 | 0.2074 | 0.2013 | 3.13 | 1.07 | — | 0.97× |
| `bbox.0.01` | 100,000 | 0.6016 | 0.5982 | 1.47 | 0.2494 | — | 0.99× |
| `query.0.01` | 100,000 | 0.6375 | 0.6276 | 2.14 | 0.2877 | — | 0.98× |
| `bbox.0.1` | 100,000 | 4.32 | 4.29 | 6.99 | 3.65 | — | 0.99× |
| `query.0.1` | 100,000 | 4.42 | 4.34 | 59.30 | 3.82 | — | 0.98× |
| `bbox.0.9` | 100,000 | 116.97 | 113.52 | 477.32 | 194.71 | — | 0.97× |
| `query.0.9` | 100,000 | 117.28 | 113.71 | 12776.12 | 192.10 | — | 0.97× |
| `nearest.128` | 100,000 | 45.13 | 45.14 | 159.54 | 192.24 | — | 1.00× |
| `nearest.bounded.128` | 100,000 | 31.28 | 30.63 | 115.04 | 312.48 | — | 0.98× |
| `query.dwithin.small` | 100,000 | 0.6460 | 0.6306 | 3.22 | 0.7602 | — | 0.98× |
| `query.dwithin` | 100,000 | 226.72 | 227.08 | 5586.83 | 2221.79 | — | 1.00× |
| `query.hole` | 100,000 | 219.16 | 218.10 | 14386.83 | 6565.58 | — | 1.00× |
| `query.triangle` | 100,000 | 274.62 | 272.72 | 13444.67 | 4856.12 | — | 0.99× |
| `query.concave` | 100,000 | 342.32 | 338.95 | 14953.29 | 5914.58 | — | 0.99× |
| `query.disjoint.first` | 100,000 | 24.04 | 23.12 | 1.96 | 22.62 | — | 0.96× |
| `tree.geometries` | 100,000 | 9275.17 | 9560.29 | 238.55 | 18573.79 | — | 1.03× |
| `cluster.build` | 100,000 | 4363.46 | 4468.92 | 10820.54 | 6717.88 | — | 1.02× |
| `cluster.nearest` | 100,000 | 0.5324 | 0.5373 | 3.13 | 1.70 | — | 1.01× |
| `from_wkb.xyz.0` | 65,536 | 46.75 | 49.25 | 504.68 | 37.67 | — | 1.05× |
| `to_wkb.xyz.0` | 65,536 | 40.96 | 41.84 | 1706.58 | — | — | 1.02× |
| `from_wkb.xyz.1` | 65,536 | 29.03 | 31.73 | 466.22 | 36.87 | — | 1.09× |
| `to_wkb.xyz` | 65,536 | 20.60 | 21.62 | 1640.12 | 48.42 | — | 1.05× |
| `from_wkb.multipoint` | 65,536 | 417.85 | 416.89 | 5413.38 | 1368.29 | — | 1.00× |
| `to_wkb.multipoint` | 65,536 | 35.87 | 36.77 | 2790.79 | 294.62 | — | 1.02× |
| `route.encode` | 65,536 | 233.18 | 232.44 | — | 749.71 | 1219.75 | 1.00× |
| `route.decode` | 65,536 | 440.57 | 443.01 | — | 520.43 | 2696.79 | 1.01× |
| `route.encode.short` | 65,536 | 220.85 | 222.52 | — | 364.71 | — | 1.01× |
| `route.encode.jumps` | 65,536 | 832.46 | 894.81 | — | 1177.71 | — | 1.07× |
| `route.encode_xyz` | 65,536 | 305.45 | 308.28 | — | — | — | 1.01× |
| `route.decode_xyz` | 65,536 | 616.77 | 609.90 | — | — | — | 0.99× |

## Memory by stage

Peak RSS (MiB) · [All 4 cases](geometry-memory.csv)

| Operation | Size | notshapely | Baseline | Shapely | gometry | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Input` | 100,000 | 33.09 | 32.84 | 33.88 | 40.42 | 0.99× |
| `Points` | 100,000 | 58.06 | 57.80 | 54.08 | 48.47 | 1.00× |
| `Tree` | 100,000 | 58.17 | 57.89 | 65.88 | 49.09 | 1.00× |
| `Snapshot` | 100,000 | 82.50 | 82.22 | 65.88 | 82.53 | 1.00× |

<!-- benchmark:end -->
