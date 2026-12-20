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
| `intersection` | 4 | 4.06 | 4.03 | 6.55 | 3.90 | — | 0.99× |
| `union` | 4 | 2.68 | 2.63 | 6.58 | 4.06 | — | 0.98× |
| `difference` | 4 | 2.44 | 2.37 | 6.37 | 4.01 | — | 0.97× |
| `symmetric_difference` | 4 | 8.36 | 8.27 | 6.62 | 4.17 | — | 0.99× |
| `bent.locate.first` | 65,536 | 215.92 | 213.67 | 692.96 | 2282.17 | — | 0.99× |
| `bent.locate.second` | 65,536 | 101.54 | 98.88 | 701.83 | 1.29 | — | 0.97× |
| `bent.locate` | 65,536 | 0.1991 | 0.2009 | 716.77 | 0.9030 | — | 1.01× |
| `bent.interpolate` | 65,536 | 0.2029 | 0.2009 | 483.45 | 0.2692 | — | 0.99× |
| `jumps.locate.first` | 65,536 | 214.96 | 213.58 | 1402.29 | 5929.38 | — | 0.99× |
| `jumps.locate.second` | 65,536 | 251.92 | 245.71 | 1394.75 | 3544.83 | — | 0.98× |
| `jumps.locate` | 65,536 | 217.11 | 216.29 | 1393.71 | 3551.38 | — | 1.00× |
| `jumps.interpolate` | 65,536 | 0.2035 | 0.2013 | 455.40 | 0.2640 | — | 0.99× |
| `area` | 65,536 | 0.0394 | 0.0399 | 49.82 | 43.00 | — | 1.01× |
| `length` | 65,536 | 0.0394 | 0.0397 | 40.10 | 58.28 | — | 1.01× |
| `bounds` | 65,536 | 0.0624 | 0.0633 | 0.7405 | 0.0536 | — | 1.01× |
| `area.first` | 65,536 | 48.96 | 48.83 | 49.83 | 43.00 | — | 1.00× |
| `length.first` | 65,536 | 48.79 | 48.75 | 40.71 | 57.96 | — | 1.00× |
| `bounds.first` | 65,536 | 24.12 | 22.04 | 1.12 | 22.25 | — | 0.91× |
| `contains.inside` | 65,536 | 0.0538 | 0.0537 | 76.46 | 0.1726 | — | 1.00× |
| `contains.edge` | 65,536 | 0.0475 | 0.0481 | 0.8737 | 0.2169 | — | 1.01× |
| `contains.outside` | 65,536 | 0.0425 | 0.0430 | 0.6681 | 0.1192 | — | 1.01× |
| `contains.corner` | 65,536 | 0.0570 | 0.0572 | 64.43 | 0.1435 | — | 1.00× |
| `from_wkb` | 65,536 | 38.12 | 38.22 | 435.91 | 24.61 | — | 1.00× |
| `to_wkb` | 65,536 | 24.11 | 24.20 | 1109.83 | 37.82 | — | 1.00× |
| `to_wkt` | 65,536 | 3546.92 | 3597.75 | 5674.17 | 4583.33 | — | 1.01× |
| `from_wkt` | 65,536 | 1534.29 | 1525.21 | 5582.38 | 1899.00 | — | 0.99× |
| `to_geojson` | 65,536 | 3753.21 | 3768.79 | 12267.42 | 4498.79 | — | 1.00× |
| `from_geojson` | 65,536 | 6875.71 | 6985.71 | 21794.83 | 12328.71 | — | 1.02× |
| `shared.from_wkt` | 65,536 | 1669.25 | 1668.33 | 7340.67 | 1755.25 | — | 1.00× |
| `shared.from_geojson` | 65,536 | 6970.71 | 7009.04 | 21947.75 | 12132.08 | — | 1.01× |
| `ordered.from_json` | 65,536 | 11888.29 | 11868.25 | — | — | — | 1.00× |
| `locate.first` | 65,536 | 229.50 | 228.08 | 722.54 | 9739.67 | — | 0.99× |
| `locate.second` | 65,536 | 96.71 | 96.21 | 717.12 | 7812.75 | — | 0.99× |
| `locate` | 65,536 | 0.2006 | 0.2009 | 762.92 | 7811.12 | — | 1.00× |
| `interpolate.first` | 65,536 | 54.33 | 51.75 | 416.08 | 179.58 | — | 0.95× |
| `interpolate` | 65,536 | 0.1917 | 0.1967 | 456.36 | 0.2501 | — | 1.03× |
| `encode` | 65,536 | 226.51 | 224.36 | — | 515.22 | 749.21 | 0.99× |
| `decode` | 65,536 | 322.25 | 310.12 | — | 398.62 | 2476.25 | 0.96× |
| `loop` | 10,000 | 381.03 | 383.99 | 6767.29 | 1820.50 | — | 1.01× |
| `points` | 100,000 | 8998.21 | 9327.42 | 7720.71 | 16217.17 | — | 1.04× |
| `distance` | 100,000 | 641.08 | 668.58 | 1675.92 | 945.71 | — | 1.04× |
| `points+distance` | 100,000 | 9657.42 | 10346.08 | 9462.79 | 16728.17 | — | 1.07× |
| `points.bounds` | 100,000 | 427.70 | 426.22 | 653.31 | 247.54 | — | 1.00× |
| `points.is_empty` | 100,000 | 411.75 | 414.91 | 321.39 | 0.5493 | — | 1.01× |
| `dwithin.scalar` | 100,000 | 717.71 | 748.56 | 1943.00 | 857.38 | — | 1.04× |
| `dwithin.array` | 100,000 | 708.48 | 748.19 | 1358.21 | 2374.54 | — | 1.06× |
| `build` | 100,000 | 2123.04 | 2093.42 | 10746.92 | 6770.79 | — | 0.99× |
| `nearest` | 100,000 | 0.2053 | 0.2029 | 3.04 | 1.07 | — | 0.99× |
| `bbox.0.01` | 100,000 | 0.6111 | 0.5988 | 1.46 | 0.2447 | — | 0.98× |
| `query.0.01` | 100,000 | 0.6345 | 0.6323 | 2.08 | 0.2796 | — | 1.00× |
| `bbox.0.1` | 100,000 | 4.35 | 4.39 | 6.91 | 3.62 | — | 1.01× |
| `query.0.1` | 100,000 | 4.33 | 4.37 | 54.14 | 3.67 | — | 1.01× |
| `bbox.0.9` | 100,000 | 113.45 | 113.69 | 469.98 | 184.41 | — | 1.00× |
| `query.0.9` | 100,000 | 114.32 | 114.49 | 10967.33 | 185.93 | — | 1.00× |
| `nearest.128` | 100,000 | 43.82 | 45.92 | 158.89 | 188.94 | — | 1.05× |
| `nearest.bounded.128` | 100,000 | 30.07 | 31.50 | 114.84 | 308.40 | — | 1.05× |
| `query.dwithin.small` | 100,000 | 0.6376 | 0.6437 | 3.27 | 0.7388 | — | 1.01× |
| `query.dwithin` | 100,000 | 221.15 | 223.43 | 5373.29 | 2229.00 | — | 1.01× |
| `query.hole` | 100,000 | 217.08 | 219.48 | 12934.79 | 6629.71 | — | 1.01× |
| `query.triangle` | 100,000 | 272.65 | 276.03 | 10086.46 | 5020.58 | — | 1.01× |
| `query.concave` | 100,000 | 335.68 | 335.63 | 13850.96 | 5945.29 | — | 1.00× |
| `query.disjoint.first` | 100,000 | 20.88 | 22.88 | 1.92 | 22.88 | — | 1.10× |
| `tree.geometries` | 100,000 | 9013.17 | 9267.04 | 239.64 | 18879.00 | — | 1.03× |
| `cluster.build` | 100,000 | 4405.92 | 4395.67 | 10920.96 | 6734.08 | — | 1.00× |
| `cluster.nearest` | 100,000 | 0.5439 | 0.5365 | 3.15 | 1.69 | — | 0.99× |
| `from_wkb.xyz.0` | 65,536 | 45.72 | 48.51 | 503.23 | 37.53 | — | 1.06× |
| `to_wkb.xyz.0` | 65,536 | 40.94 | 42.91 | 1646.38 | — | — | 1.05× |
| `from_wkb.xyz.1` | 65,536 | 26.55 | 28.05 | 481.33 | 36.73 | — | 1.06× |
| `to_wkb.xyz` | 65,536 | 18.74 | 20.50 | 1648.00 | 48.40 | — | 1.09× |
| `from_wkb.multipoint` | 65,536 | 413.82 | 413.76 | 5362.08 | 1373.75 | — | 1.00× |
| `to_wkb.multipoint` | 65,536 | 35.97 | 36.15 | 2763.83 | 293.93 | — | 1.01× |
| `route.encode` | 65,536 | 227.24 | 230.59 | — | 741.52 | 1223.83 | 1.01× |
| `route.decode` | 65,536 | 430.48 | 448.62 | — | 511.46 | 2690.96 | 1.04× |
| `route.encode.short` | 65,536 | 219.23 | 220.66 | — | 361.80 | — | 1.01× |
| `route.encode.jumps` | 65,536 | 825.25 | 876.00 | — | 1183.33 | — | 1.06× |
| `route.encode_xyz` | 65,536 | 315.24 | 307.01 | — | — | — | 0.97× |
| `route.decode_xyz` | 65,536 | 614.62 | 641.32 | — | — | — | 1.04× |

## Memory by stage

Peak RSS (MiB) · [All 4 cases](geometry-memory.csv)

| Operation | Size | notshapely | Baseline | Shapely | gometry | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Input` | 100,000 | 33.06 | 32.92 | 33.88 | 40.27 | 1.00× |
| `Points` | 100,000 | 58.02 | 57.88 | 54.06 | 48.30 | 1.00× |
| `Tree` | 100,000 | 58.12 | 57.97 | 65.84 | 48.92 | 1.00× |
| `Snapshot` | 100,000 | 82.45 | 82.30 | 65.84 | 82.36 | 1.00× |

<!-- benchmark:end -->
