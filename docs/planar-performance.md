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
| `intersection` | 4 | 4.01 | 3.99 | 6.59 | 3.86 | — | 0.99× |
| `union` | 4 | 2.66 | 2.57 | 6.42 | 4.02 | — | 0.97× |
| `difference` | 4 | 2.41 | 2.36 | 6.38 | 3.95 | — | 0.98× |
| `symmetric_difference` | 4 | 8.26 | 8.36 | 6.70 | 4.18 | — | 1.01× |
| `bent.locate.first` | 65,536 | 213.00 | 213.46 | 689.12 | 2265.00 | — | 1.00× |
| `bent.locate.second` | 65,536 | 98.54 | 174.88 | 691.46 | 1.25 | — | 1.77× |
| `bent.locate` | 65,536 | 0.1969 | 0.5843 | 692.79 | 0.9049 | — | 2.97× |
| `bent.interpolate` | 65,536 | 0.2051 | 0.2017 | 447.96 | 0.2629 | — | 0.98× |
| `jumps.locate.first` | 65,536 | 213.00 | 214.62 | 1407.79 | 5928.79 | — | 1.01× |
| `jumps.locate.second` | 65,536 | 246.54 | 249.88 | 1399.58 | 3552.92 | — | 1.01× |
| `jumps.locate` | 65,536 | 213.97 | 213.64 | 1380.96 | 3546.33 | — | 1.00× |
| `jumps.interpolate` | 65,536 | 0.2116 | 0.2036 | 448.36 | 0.2698 | — | 0.96× |
| `area` | 65,536 | 0.0397 | 0.0392 | 49.97 | 42.99 | — | 0.99× |
| `length` | 65,536 | 0.0395 | 0.0393 | 40.26 | 58.32 | — | 0.99× |
| `bounds` | 65,536 | 0.0636 | 0.0626 | 0.7355 | 0.0536 | — | 0.98× |
| `area.first` | 65,536 | 48.79 | 48.79 | 49.71 | 43.00 | — | 1.00× |
| `length.first` | 65,536 | 48.46 | 52.96 | 40.67 | 58.00 | — | 1.09× |
| `bounds.first` | 65,536 | 23.12 | 23.88 | 1.08 | 22.25 | — | 1.03× |
| `contains.inside` | 65,536 | 0.0523 | 0.0736 | 76.14 | 0.1719 | — | 1.41× |
| `contains.edge` | 65,536 | 0.0486 | 0.0476 | 0.8694 | 0.2158 | — | 0.98× |
| `contains.outside` | 65,536 | 0.0431 | 0.0423 | 0.6631 | 0.1187 | — | 0.98× |
| `contains.corner` | 65,536 | 0.0577 | 0.1124 | 64.53 | 0.1415 | — | 1.95× |
| `from_wkb` | 65,536 | 37.95 | 37.99 | 434.04 | 24.74 | — | 1.00× |
| `to_wkb` | 65,536 | 24.18 | 24.08 | 1117.92 | 37.83 | — | 1.00× |
| `to_wkt` | 65,536 | 3588.17 | 3580.96 | 5719.25 | 4569.08 | — | 1.00× |
| `from_wkt` | 65,536 | 1538.62 | 1521.38 | 5579.42 | 1894.62 | — | 0.99× |
| `to_geojson` | 65,536 | 3762.50 | 3778.79 | 12222.67 | 4513.50 | — | 1.00× |
| `from_geojson` | 65,536 | 6792.92 | 6920.75 | 21851.12 | 12036.42 | — | 1.02× |
| `shared.from_wkt` | 65,536 | 1675.12 | 1669.25 | 7330.25 | 1754.92 | — | 1.00× |
| `shared.from_geojson` | 65,536 | 6786.08 | 6972.75 | 22274.88 | 12086.50 | — | 1.03× |
| `ordered.from_json` | 65,536 | 11734.54 | 11845.04 | — | — | — | 1.01× |
| `locate.first` | 65,536 | 230.33 | 227.62 | 713.79 | 9694.17 | — | 0.99× |
| `locate.second` | 65,536 | 97.04 | 146.92 | 715.67 | 7581.79 | — | 1.51× |
| `locate` | 65,536 | 0.2036 | 0.6032 | 717.40 | 7534.04 | — | 2.96× |
| `interpolate.first` | 65,536 | 52.88 | 52.92 | 411.50 | 173.88 | — | 1.00× |
| `interpolate` | 65,536 | 0.1891 | 0.1966 | 415.65 | 0.2450 | — | 1.04× |
| `encode` | 65,536 | 224.48 | 225.61 | — | 518.36 | 724.42 | 1.01× |
| `decode` | 65,536 | 299.03 | 297.83 | — | 384.80 | 2628.00 | 1.00× |
| `loop` | 10,000 | 374.95 | 384.74 | 6698.54 | 1832.38 | — | 1.03× |
| `points` | 100,000 | 9124.42 | 9481.92 | 7822.79 | 16083.42 | — | 1.04× |
| `distance` | 100,000 | 670.19 | 680.29 | 1687.62 | 917.88 | — | 1.02× |
| `points+distance` | 100,000 | 10247.21 | 10340.58 | 9631.33 | 17028.67 | — | 1.01× |
| `points.bounds` | 100,000 | 428.18 | 427.51 | 655.17 | 247.31 | — | 1.00× |
| `points.is_empty` | 100,000 | 411.17 | 417.88 | 316.72 | 0.6052 | — | 1.02× |
| `dwithin.scalar` | 100,000 | 747.77 | 747.48 | 1889.50 | 866.25 | — | 1.00× |
| `dwithin.array` | 100,000 | 730.08 | 742.92 | 1342.33 | 2347.17 | — | 1.02× |
| `build` | 100,000 | 2096.92 | 2661.71 | 10758.17 | 6705.25 | — | 1.27× |
| `nearest` | 100,000 | 0.2015 | 0.6130 | 3.05 | 1.09 | — | 3.04× |
| `bbox.0.01` | 100,000 | 0.5982 | 0.6116 | 1.49 | 0.2448 | — | 1.02× |
| `query.0.01` | 100,000 | 0.6234 | 0.6461 | 2.09 | 0.2874 | — | 1.04× |
| `bbox.0.1` | 100,000 | 4.32 | 4.46 | 6.80 | 3.60 | — | 1.03× |
| `query.0.1` | 100,000 | 4.38 | 4.50 | 54.91 | 3.69 | — | 1.03× |
| `bbox.0.9` | 100,000 | 113.21 | 138.55 | 462.55 | 185.39 | — | 1.22× |
| `query.0.9` | 100,000 | 113.26 | 138.06 | 12090.21 | 183.75 | — | 1.22× |
| `nearest.128` | 100,000 | 45.91 | 124.38 | 156.33 | 190.06 | — | 2.71× |
| `nearest.bounded.128` | 100,000 | 31.11 | 118.67 | 113.56 | 306.85 | — | 3.81× |
| `query.dwithin.small` | 100,000 | 0.6382 | 0.6278 | 3.22 | 0.7434 | — | 0.98× |
| `query.dwithin` | 100,000 | 222.73 | 211.39 | 5574.04 | 2215.21 | — | 0.95× |
| `query.hole` | 100,000 | 217.34 | 944.92 | 13153.67 | 6568.62 | — | 4.35× |
| `query.triangle` | 100,000 | 273.37 | 1307.46 | 9686.92 | 4862.29 | — | 4.78× |
| `query.concave` | 100,000 | 332.06 | 1682.12 | 14013.83 | 5908.75 | — | 5.07× |
| `query.disjoint.first` | 100,000 | 21.96 | 20.50 | 2.12 | 22.54 | — | 0.93× |
| `tree.geometries` | 100,000 | 9363.58 | 9036.88 | 238.62 | 17955.08 | — | 0.97× |
| `cluster.build` | 100,000 | 4415.25 | 4893.92 | 10926.00 | 6735.96 | — | 1.11× |
| `cluster.nearest` | 100,000 | 0.5262 | 0.6418 | 3.15 | 1.71 | — | 1.22× |
| `from_wkb.xyz.0` | 65,536 | 45.62 | 44.71 | 501.16 | 37.51 | — | 0.98× |
| `to_wkb.xyz.0` | 65,536 | 40.93 | 40.93 | 1629.46 | — | — | 1.00× |
| `from_wkb.xyz.1` | 65,536 | 27.78 | 27.69 | 480.34 | 36.96 | — | 1.00× |
| `to_wkb.xyz` | 65,536 | 20.67 | 18.78 | 1606.75 | 48.24 | — | 0.91× |
| `from_wkb.multipoint` | 65,536 | 412.91 | 414.36 | 5261.54 | 1359.96 | — | 1.00× |
| `to_wkb.multipoint` | 65,536 | 35.80 | 36.06 | 2754.50 | 292.29 | — | 1.01× |
| `route.encode` | 65,536 | 225.95 | 226.36 | — | 728.92 | 1241.71 | 1.00× |
| `route.decode` | 65,536 | 436.90 | 429.78 | — | 517.36 | 2744.04 | 0.98× |
| `route.encode.short` | 65,536 | 219.99 | 218.36 | — | 361.42 | — | 0.99× |
| `route.encode.jumps` | 65,536 | 838.48 | 880.29 | — | 1192.21 | — | 1.05× |
| `route.encode_xyz` | 65,536 | 323.13 | 305.87 | — | — | — | 0.95× |
| `route.decode_xyz` | 65,536 | 610.64 | 595.12 | — | — | — | 0.97× |

## Memory by stage

Peak RSS (MiB) · [All 4 cases](geometry-memory.csv)

| Operation | Size | notshapely | Baseline | Shapely | gometry | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Input` | 100,000 | 32.92 | 32.98 | 33.92 | 40.36 | 1.00× |
| `Points` | 100,000 | 57.89 | 57.92 | 54.12 | 48.41 | 1.00× |
| `Tree` | 100,000 | 57.98 | 58.53 | 65.92 | 49.03 | 1.01× |
| `Snapshot` | 100,000 | 82.31 | 82.86 | 65.92 | 82.47 | 1.01× |

<!-- benchmark:end -->
