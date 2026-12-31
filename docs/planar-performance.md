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
| `intersection` | 4 | 3.67 | 4.10 | 6.54 | 3.92 | — | 1.12× |
| `union` | 4 | 2.44 | 2.74 | 6.43 | 4.17 | — | 1.12× |
| `difference` | 4 | 2.16 | 2.38 | 6.34 | 4.04 | — | 1.10× |
| `symmetric_difference` | 4 | 7.41 | 8.50 | 6.56 | 4.36 | — | 1.15× |
| `bent.locate.first` | 65,536 | 229.46 | 249.67 | 700.54 | 2354.75 | — | 1.09× |
| `bent.locate.second` | 65,536 | 100.58 | 111.17 | 716.67 | 1.75 | — | 1.11× |
| `bent.locate` | 65,536 | 0.1986 | 0.2153 | 782.33 | 0.9311 | — | 1.08× |
| `bent.interpolate` | 65,536 | 0.1908 | 0.2089 | 510.00 | 0.2694 | — | 1.09× |
| `jumps.locate.first` | 65,536 | 229.33 | 247.25 | 1414.17 | 6000.88 | — | 1.08× |
| `jumps.locate.second` | 65,536 | 273.08 | 286.75 | 1436.33 | 3572.21 | — | 1.05× |
| `jumps.locate` | 65,536 | 236.13 | 258.28 | 1490.92 | 3612.38 | — | 1.09× |
| `jumps.interpolate` | 65,536 | 0.2007 | 0.2098 | 511.65 | 0.2787 | — | 1.05× |
| `area` | 65,536 | 0.0407 | 0.0422 | 51.17 | 44.83 | — | 1.04× |
| `length` | 65,536 | 0.0408 | 0.0429 | 42.33 | 60.19 | — | 1.05× |
| `bounds` | 65,536 | 0.0676 | 0.0694 | 0.7579 | 0.0558 | — | 1.03× |
| `area.first` | 65,536 | 57.38 | 58.46 | 51.88 | 45.04 | — | 1.02× |
| `length.first` | 65,536 | 51.12 | 54.08 | 42.75 | 60.42 | — | 1.06× |
| `bounds.first` | 65,536 | 42.04 | 41.79 | 1.96 | 23.29 | — | 0.99× |
| `contains.inside` | 65,536 | 0.0572 | 0.0544 | 92.95 | 0.1822 | — | 0.95× |
| `contains.edge` | 65,536 | 0.0519 | 0.0528 | 0.9700 | 0.2225 | — | 1.02× |
| `contains.outside` | 65,536 | 0.0464 | 0.0508 | 0.7637 | 0.1292 | — | 1.09× |
| `contains.corner` | 65,536 | 0.0588 | 0.0625 | 83.75 | 0.1548 | — | 1.06× |
| `from_wkb` | 65,536 | 39.93 | 42.98 | 462.68 | 26.37 | — | 1.08× |
| `to_wkb` | 65,536 | 24.17 | 29.17 | 1245.62 | 39.76 | — | 1.21× |
| `to_wkt` | 65,536 | 3620.96 | 4031.71 | 5841.46 | 4648.88 | — | 1.11× |
| `from_wkt` | 65,536 | 1441.54 | 1560.33 | 5774.21 | 1951.71 | — | 1.08× |
| `to_geojson` | 65,536 | 3825.83 | 4377.62 | 12678.58 | 4643.21 | — | 1.14× |
| `from_geojson` | 65,536 | 6615.96 | 7837.38 | 24193.42 | 12984.83 | — | 1.18× |
| `shared.from_wkt` | 65,536 | 1624.17 | 1944.75 | 7805.17 | 1936.46 | — | 1.20× |
| `shared.from_geojson` | 65,536 | 6656.79 | 8395.50 | 24369.04 | 12646.92 | — | 1.26× |
| `ordered.from_json` | 65,536 | 11041.62 | 11697.00 | — | — | — | 1.06× |
| `locate.first` | 65,536 | 253.83 | 256.38 | 785.17 | 10893.75 | — | 1.01× |
| `locate.second` | 65,536 | 97.58 | 106.17 | 807.12 | 8505.83 | — | 1.09× |
| `locate` | 65,536 | 0.2050 | 0.2277 | 814.31 | 8639.42 | — | 1.11× |
| `interpolate.first` | 65,536 | 56.12 | 59.17 | 464.75 | 195.54 | — | 1.05× |
| `interpolate` | 65,536 | 0.1791 | 0.1984 | 478.54 | 0.2689 | — | 1.11× |
| `encode` | 65,536 | 235.74 | 259.36 | — | 580.15 | 837.06 | 1.10× |
| `decode` | 65,536 | 330.55 | 338.31 | — | 436.07 | 2858.58 | 1.02× |
| `loop` | 10,000 | 427.34 | 461.32 | 7447.54 | 2033.46 | — | 1.08× |
| `points` | 100,000 | 7623.79 | 18696.46 | 8275.04 | 18017.50 | — | 2.45× |
| `distance` | 100,000 | 572.04 | 686.08 | 1763.38 | 1043.75 | — | 1.20× |
| `points+distance` | 100,000 | 8147.71 | 21646.25 | 9974.79 | 18687.83 | — | 2.66× |
| `points.bounds` | 100,000 | 340.16 | 398.25 | 699.06 | 272.61 | — | 1.17× |
| `points.is_empty` | 100,000 | 333.51 | 369.15 | 357.70 | 0.6212 | — | 1.11× |
| `dwithin.scalar` | 100,000 | 651.99 | 741.42 | 2077.29 | 943.65 | — | 1.14× |
| `dwithin.array` | 100,000 | 687.83 | 816.08 | 1434.79 | 2589.88 | — | 1.19× |
| `build` | 100,000 | 2227.50 | 2806.88 | 11046.42 | 7171.96 | — | 1.26× |
| `nearest` | 100,000 | 0.2103 | 0.2138 | 3.07 | 1.12 | — | 1.02× |
| `bbox.0.01` | 100,000 | 0.5674 | 0.6360 | 1.51 | 0.2688 | — | 1.12× |
| `query.0.01` | 100,000 | 0.6179 | 0.6648 | 2.16 | 0.3081 | — | 1.08× |
| `bbox.0.1` | 100,000 | 4.18 | 4.27 | 7.29 | 3.91 | — | 1.02× |
| `query.0.1` | 100,000 | 4.10 | 4.36 | 62.04 | 3.96 | — | 1.06× |
| `bbox.0.9` | 100,000 | 123.32 | 127.98 | 500.14 | 196.97 | — | 1.04× |
| `query.0.9` | 100,000 | 123.12 | 127.65 | 17219.62 | 203.44 | — | 1.04× |
| `nearest.128` | 100,000 | 45.02 | 50.37 | 171.40 | 200.28 | — | 1.12× |
| `nearest.bounded.128` | 100,000 | 28.99 | 32.85 | 121.03 | 316.69 | — | 1.13× |
| `query.dwithin.small` | 100,000 | 0.6660 | 0.7035 | 3.34 | 0.7701 | — | 1.06× |
| `query.dwithin` | 100,000 | 223.99 | 244.01 | 5220.54 | 2303.04 | — | 1.09× |
| `query.hole` | 100,000 | 227.96 | 252.21 | 12165.71 | 7039.12 | — | 1.11× |
| `query.triangle` | 100,000 | 298.03 | 337.56 | 9779.88 | 5295.25 | — | 1.13× |
| `query.concave` | 100,000 | 330.56 | 377.83 | 13992.83 | 6224.12 | — | 1.14× |
| `query.disjoint.first` | 100,000 | 43.42 | 46.00 | 1.96 | 24.96 | — | 1.06× |
| `tree.geometries` | 100,000 | 8005.00 | 20340.46 | 240.93 | 19865.83 | — | 2.54× |
| `cluster.build` | 100,000 | 4735.71 | 4941.88 | 10921.38 | 6998.67 | — | 1.04× |
| `cluster.nearest` | 100,000 | 0.5162 | 0.5703 | 3.19 | 1.81 | — | 1.10× |
| `from_wkb.xyz.0` | 65,536 | 39.64 | 45.08 | 505.98 | 38.65 | — | 1.14× |
| `to_wkb.xyz.0` | 65,536 | 41.39 | 50.08 | 1710.54 | — | — | 1.21× |
| `from_wkb.xyz.1` | 65,536 | 29.11 | 39.00 | 497.76 | 38.90 | — | 1.34× |
| `to_wkb.xyz` | 65,536 | 20.87 | 26.02 | 1752.92 | 48.64 | — | 1.25× |
| `from_wkb.multipoint` | 65,536 | 296.99 | 327.50 | 5504.96 | 1965.92 | — | 1.10× |
| `to_wkb.multipoint` | 65,536 | 35.77 | 43.26 | 2885.17 | 298.44 | — | 1.21× |
| `route.encode` | 65,536 | 237.38 | 249.96 | — | 774.85 | 1338.38 | 1.05× |
| `route.decode` | 65,536 | 432.85 | 480.06 | — | 559.31 | 2871.17 | 1.11× |
| `route.encode.short` | 65,536 | 222.78 | 255.63 | — | 396.20 | — | 1.15× |
| `route.encode.jumps` | 65,536 | 774.46 | 981.79 | — | 1206.96 | — | 1.27× |
| `route.encode_xyz` | 65,536 | 342.69 | 365.79 | — | — | — | 1.07× |
| `route.decode_xyz` | 65,536 | 662.33 | 689.48 | — | — | — | 1.04× |

## Memory by stage

Peak RSS (MiB) · [All 4 cases](geometry-memory.csv)

| Operation | Size | notshapely | Baseline | Shapely | gometry | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Input` | 100,000 | 32.77 | 32.53 | 33.67 | 40.20 | 0.99× |
| `Points` | 100,000 | 57.80 | 57.59 | 53.89 | 48.23 | 1.00× |
| `Tree` | 100,000 | 57.88 | 57.67 | 65.69 | 48.86 | 1.00× |
| `Snapshot` | 100,000 | 82.22 | 82.02 | 65.69 | 82.30 | 1.00× |

<!-- benchmark:end -->
