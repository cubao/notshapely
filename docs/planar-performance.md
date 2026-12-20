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
| `intersection` | 4 | 4.40 | 4.51 | 7.25 | 4.23 | — | 1.02× |
| `union` | 4 | 2.92 | 2.97 | 7.11 | 4.46 | — | 1.02× |
| `difference` | 4 | 2.64 | 2.69 | 7.12 | 4.36 | — | 1.02× |
| `symmetric_difference` | 4 | 9.08 | 9.29 | 7.29 | 4.60 | — | 1.02× |
| `bent.locate.first` | 65,536 | 235.96 | 241.92 | 759.50 | 2579.88 | — | 1.03× |
| `bent.locate.second` | 65,536 | 110.96 | 198.21 | 761.71 | 2.38 | — | 1.79× |
| `bent.locate` | 65,536 | 0.2169 | 0.6381 | 759.46 | 1.00 | — | 2.94× |
| `bent.interpolate` | 65,536 | 0.2185 | 0.2281 | 492.92 | 0.2889 | — | 1.04× |
| `jumps.locate.first` | 65,536 | 236.00 | 245.17 | 1501.04 | 7299.79 | — | 1.04× |
| `jumps.locate.second` | 65,536 | 274.71 | 282.88 | 1527.08 | 3952.33 | — | 1.03× |
| `jumps.locate` | 65,536 | 237.56 | 246.27 | 1517.29 | 3910.42 | — | 1.04× |
| `jumps.interpolate` | 65,536 | 0.2308 | 0.2393 | 500.31 | 0.2971 | — | 1.04× |
| `area` | 65,536 | 0.0432 | 0.0432 | 53.77 | 47.71 | — | 1.00× |
| `length` | 65,536 | 0.0428 | 0.0434 | 43.96 | 64.08 | — | 1.01× |
| `bounds` | 65,536 | 0.0675 | 0.0699 | 0.7949 | 0.0595 | — | 1.04× |
| `area.first` | 65,536 | 54.25 | 55.38 | 54.08 | 47.75 | — | 1.02× |
| `length.first` | 65,536 | 50.71 | 60.12 | 44.33 | 64.88 | — | 1.19× |
| `bounds.first` | 65,536 | 23.42 | 26.92 | 1.54 | 24.62 | — | 1.15× |
| `contains.inside` | 65,536 | 0.0581 | 0.0826 | 82.95 | 0.1904 | — | 1.42× |
| `contains.edge` | 65,536 | 0.0523 | 0.0545 | 0.9372 | 0.2379 | — | 1.04× |
| `contains.outside` | 65,536 | 0.0464 | 0.0494 | 0.7345 | 0.1319 | — | 1.06× |
| `contains.corner` | 65,536 | 0.0621 | 0.1267 | 71.30 | 0.1567 | — | 2.04× |
| `from_wkb` | 65,536 | 42.44 | 43.70 | 480.45 | 27.55 | — | 1.03× |
| `to_wkb` | 65,536 | 26.83 | 27.02 | 1281.04 | 42.23 | — | 1.01× |
| `to_wkt` | 65,536 | 3882.25 | 3960.46 | 6235.79 | 4938.12 | — | 1.02× |
| `from_wkt` | 65,536 | 1701.29 | 1761.33 | 6268.17 | 2090.67 | — | 1.04× |
| `to_geojson` | 65,536 | 4205.25 | 4151.62 | 13629.21 | 4859.58 | — | 0.99× |
| `from_geojson` | 65,536 | 7922.04 | 8060.33 | 24393.42 | 13539.21 | — | 1.02× |
| `shared.from_wkt` | 65,536 | 1922.79 | 1875.04 | 8040.50 | 1903.50 | — | 0.98× |
| `shared.from_geojson` | 65,536 | 7597.08 | 7547.46 | 23830.29 | 13707.12 | — | 0.99× |
| `ordered.from_json` | 65,536 | 13525.17 | 13622.12 | — | — | — | 1.01× |
| `locate.first` | 65,536 | 257.62 | 241.04 | 791.25 | 11081.00 | — | 0.94× |
| `locate.second` | 65,536 | 108.04 | 156.75 | 795.88 | 8527.29 | — | 1.45× |
| `locate` | 65,536 | 0.2210 | 0.6357 | 799.90 | 8575.04 | — | 2.88× |
| `interpolate.first` | 65,536 | 59.50 | 59.62 | 457.33 | 204.75 | — | 1.00× |
| `interpolate` | 65,536 | 0.2081 | 0.2230 | 464.66 | 0.2673 | — | 1.07× |
| `encode` | 65,536 | 250.98 | 258.67 | — | 570.38 | 843.04 | 1.03× |
| `decode` | 65,536 | 329.15 | 333.03 | — | 419.76 | 2833.71 | 1.01× |
| `loop` | 10,000 | 442.56 | 427.18 | 7533.12 | 2021.21 | — | 0.97× |
| `points` | 100,000 | 18514.04 | 17067.88 | 9214.17 | 18463.46 | — | 0.92× |
| `distance` | 100,000 | 749.06 | 719.42 | 1924.21 | 1005.96 | — | 0.96× |
| `points+distance` | 100,000 | 18221.88 | 14193.71 | 11287.92 | 19992.92 | — | 0.78× |
| `points.bounds` | 100,000 | 490.62 | 456.03 | 757.71 | 273.87 | — | 0.93× |
| `points.is_empty` | 100,000 | 449.57 | 434.81 | 384.32 | 0.8467 | — | 0.97× |
| `dwithin.scalar` | 100,000 | 806.25 | 777.75 | 2112.88 | 952.94 | — | 0.96× |
| `dwithin.array` | 100,000 | 799.27 | 769.52 | 1497.12 | 2602.71 | — | 0.96× |
| `build` | 100,000 | 2633.25 | 3064.29 | 12633.67 | 7731.17 | — | 1.16× |
| `nearest` | 100,000 | 0.2145 | 0.6345 | 3.26 | 1.19 | — | 2.96× |
| `bbox.0.01` | 100,000 | 0.6397 | 0.6467 | 1.57 | 0.2703 | — | 1.01× |
| `query.0.01` | 100,000 | 0.6728 | 0.6638 | 2.24 | 0.3156 | — | 0.99× |
| `bbox.0.1` | 100,000 | 4.66 | 4.71 | 7.42 | 4.01 | — | 1.01× |
| `query.0.1` | 100,000 | 4.66 | 4.69 | 60.55 | 4.02 | — | 1.01× |
| `bbox.0.9` | 100,000 | 125.55 | 142.03 | 557.47 | 212.93 | — | 1.13× |
| `query.0.9` | 100,000 | 124.38 | 143.76 | 27783.46 | 214.23 | — | 1.16× |
| `nearest.128` | 100,000 | 48.86 | 131.33 | 165.12 | 216.44 | — | 2.69× |
| `nearest.bounded.128` | 100,000 | 33.83 | 128.78 | 119.53 | 339.16 | — | 3.81× |
| `query.dwithin.small` | 100,000 | 0.6786 | 0.6951 | 3.42 | 0.8116 | — | 1.02× |
| `query.dwithin` | 100,000 | 244.80 | 226.58 | 7309.50 | 2451.75 | — | 0.93× |
| `query.hole` | 100,000 | 242.03 | 1004.08 | 18034.00 | 7219.79 | — | 4.15× |
| `query.triangle` | 100,000 | 302.26 | 1399.79 | 12848.42 | 5553.46 | — | 4.63× |
| `query.concave` | 100,000 | 394.16 | 1902.75 | 19530.21 | 6632.83 | — | 4.83× |
| `query.disjoint.first` | 100,000 | 25.71 | 26.71 | 2.21 | 25.29 | — | 1.04× |
| `tree.geometries` | 100,000 | 18259.12 | 19344.29 | 239.50 | 21547.54 | — | 1.06× |
| `cluster.build` | 100,000 | 4652.83 | 5301.92 | 11263.29 | 6872.83 | — | 1.14× |
| `cluster.nearest` | 100,000 | 0.5506 | 0.6495 | 3.13 | 1.71 | — | 1.18× |
| `from_wkb.xyz.0` | 65,536 | 48.99 | 49.76 | 519.43 | 38.84 | — | 1.02× |
| `to_wkb.xyz.0` | 65,536 | 43.45 | 43.56 | 1736.58 | — | — | 1.00× |
| `from_wkb.xyz.1` | 65,536 | 32.43 | 35.39 | 482.99 | 38.11 | — | 1.09× |
| `to_wkb.xyz` | 65,536 | 21.98 | 23.76 | 1720.75 | 50.20 | — | 1.08× |
| `from_wkb.multipoint` | 65,536 | 431.46 | 441.77 | 6035.79 | 1482.33 | — | 1.02× |
| `to_wkb.multipoint` | 65,536 | 38.49 | 38.80 | 3024.33 | 313.33 | — | 1.01× |
| `route.encode` | 65,536 | 253.89 | 250.57 | — | 814.46 | 1442.92 | 0.99× |
| `route.decode` | 65,536 | 478.62 | 483.07 | — | 579.99 | 3182.33 | 1.01× |
| `route.encode.short` | 65,536 | 245.12 | 244.10 | — | 399.94 | — | 1.00× |
| `route.encode.jumps` | 65,536 | 977.52 | 976.50 | — | 1324.00 | — | 1.00× |
| `route.encode_xyz` | 65,536 | 336.51 | 340.33 | — | — | — | 1.01× |
| `route.decode_xyz` | 65,536 | 659.01 | 660.65 | — | — | — | 1.00× |

## Memory by stage

Peak RSS (MiB) · [All 4 cases](geometry-memory.csv)

| Operation | Size | notshapely | Baseline | Shapely | gometry | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Input` | 100,000 | 32.95 | 32.95 | 33.86 | 40.42 | 1.00× |
| `Points` | 100,000 | 57.91 | 57.94 | 54.08 | 48.47 | 1.00× |
| `Tree` | 100,000 | 58.06 | 58.56 | 65.89 | 49.09 | 1.01× |
| `Snapshot` | 100,000 | 82.41 | 82.89 | 65.89 | 82.53 | 1.01× |

<!-- benchmark:end -->
