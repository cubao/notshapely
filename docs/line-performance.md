# Line queries, clipping and projection

[Run or refresh the benchmarks](benchmarks.md) · [Measurement environment](benchmarks.md#measurement-environment) · [Historical measurements](history/README.md)

A line's bounding box can cross a window even when the line misses it. Use `STRtree.query(window)` for candidate boxes, add `predicate="intersects"` to test the geometries, and call `intersection` to obtain the clipped pieces.

```python
import numpy as np
import notshapely as n

xy = np.array([[[-2, 1], [2, 1]], [[-1, 1], [1, 3]]], dtype=float)
lines = n.linestrings(xy)
tree = n.STRtree(lines)
window = n.box(0, 0, 1, 1)
candidates = tree.query(window)                       # [0, 1]
ids = tree.query(window, predicate="intersects")      # [0]
pieces = n.intersection(lines[ids], window)
assert pieces[0].length == 1
```

## Repeated queries

For `STRtree.query(..., predicate="dwithin", distance=r)`, the index expands the candidate window by one floating-point step in the radius before computing its bounds. For example, `1.1 - 0.1` rounds to 1, yet `1.1 - 1` rounds above 0.1. The wider window keeps that candidate. The distance test still uses the original inclusive radius, so a radius just below 1 excludes it. [Tree tests](../tests/test_tree.py) compare indexed results with a direct `dwithin` scan.

For long lines, the first distance or projection can scan the coordinates. Repeated calls can reuse a [hierarchy of bounding boxes](../src/notshapely/include/line_index.hpp) over consecutive groups of 16 segments. Nearest queries visit the closest child first and retain ties. Clipping visits the groups in source order. When most groups overlap the center of the line's bounds, queries fall back to a scan.

When one LineString has two vertices, [segment queries](../src/notshapely/include/line_distance.hpp) test each candidate edge with adaptive orientation predicates. Disjoint segments use the minimum of the four endpoint-to-segment distances. This shares the point projection calculation with `dwithin` and nearest queries. It also avoids subtracting a rounded projected position from a large coordinate. A long target line can reuse the same block hierarchy for a point or a segment probe. All distances use XY, including for XYZ inputs.

For a projection inside a horizontal or vertical edge, the perpendicular coordinate difference gives the distance directly. This preserves ties between edges of different lengths. When the two products of a cross product nearly cancel, projection uses the adaptive orientation calculation to recover the determinant. A power-of-two rescaling preserves exact midpoints when squaring the segment length would overflow or underflow. Point-on-line predicates use the same calculation and treat the endpoints of an open line as its boundary. See [segment distance tests](../tests/test_segment_distances.py).

For a batch of at least 256 plain two-point lines, STRtree can snapshot the endpoints directly. The [segment index](../src/notshapely/include/segment_blocks.hpp) compares the average segment span (the larger of the X and Y changes) with the longest side of the dataset's bounds divided by the square root of the segment count. Above this threshold, each segment has its own box. Shorter segments can share a box with up to three adjoining segments. A gap starts a new group. The index packs the boxes in [Hilbert order](../src/notshapely/include/packedrtree.hpp). A rectangular query that covers a whole node can collect all its descendants directly. Each candidate still refers to an input row and retains its own Z coordinates. Mixed geometry types and inputs with extra metadata use the general snapshot path. [Tree tests](../tests/test_tree.py) check both forms.

For a small polygon without holes, `intersects` tests the segment against the polygon edges while counting crossings from one endpoint. The same adaptive orientation predicate handles near-collinear contacts and ray crossings. A rectangle needs only a separating-axis check after the bounds test.

## What the script measures

[compare_fast_crossing.py](../benchmarks/compare_fast_crossing.py) generates XY roads from a fixed seed. X increases along each road so endpoint projections identify intervals unambiguously. Windows include small and large squares, a rotated rectangle and a concave polygon. The return-trip case passes the same query twice on each road, with the nearer pass on the way back.

- `line.build` includes constructing roads from coordinates and indexing them. `line.construct` and `line.index` isolate the two steps where supported. `segment.build` includes construction and indexing of two-point lines. `segment.index` times building the index over existing lines. In build rows, hits count the items supplied.
- `bbox` counts candidate boxes. `intersects` counts exact matches. fast-crossing builds a segment index with `add_polyline` and `finish`. Converting segment labels to unique road IDs includes Python work. The other libraries build separate indexes over whole roads and individual segments.
- `first` and `second` use fresh indexes for each round. Construction and earlier calls are outside the timer. The second call can include lazy indexing of segment bounds. Other queries reuse prepared inputs. `line.intersects.64` reports total time and hits across a sequence of different windows. Segment rows ending in `.48` use 48 translations of a small square or rotated rectangle. Each translation is checked separately. The reported time and hit count cover all 48 windows.
- `crop` includes exact filtering and clipping. Hits count output intervals. `crop.offsets` also returns positions along the original road. fast-crossing uses `crop_labels`. Other libraries project the clipped endpoints back onto the input. This approach assumes a simple line. For repeated visits to one location see the [PolylineSlice and PolylineField examples](../tests/test_fast_crossing.py).
- `project` and `return` compute the nearest position, offset and distance on the requested roads within radius 64. The suffix indicates the result limit. `all` requests every road in range.

Outside the timer, NumPy checks segment boxes and a Shapely scan checks matching IDs, part counts, coordinates, distances and offsets. [Differential tests](../tests/test_line_windows.py) cover tangencies, repeated vertices, holes and tied projections.

## Measurements

Times are per operation. Dashes indicate unmeasured combinations.

<!-- benchmark:begin -->

Time (µs) · [All 81 cases](line-performance.csv)

| Operation | Lines | Segments per line | Hits | notshapely | Baseline | Shapely | gometry | fast-crossing | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `line.build` | 256 | 256 | 256 | 223.98 | 225.78 | 160.05 | 358.82 | 3329.21 | 1.01× |
| `line.construct` | 256 | 256 | 256 | 84.38 | 85.69 | 153.66 | 313.05 | — | 1.02× |
| `line.index` | 256 | 256 | 256 | 83.18 | 85.49 | 4.57 | 6.37 | — | 1.03× |
| `segment.build` | 256 | 256 | 65,536 | 8959.92 | 9951.12 | 11341.46 | 6077.04 | — | 1.11× |
| `segment.index` | 256 | 256 | 65,536 | 2527.38 | 2624.33 | 4547.12 | 3298.29 | — | 1.04× |
| `line.bbox.small` | 256 | 256 | 69 | 0.9090 | 0.9156 | 2.12 | 0.4137 | — | 1.01× |
| `line.intersects.first` | 256 | 256 | 5 | 14.58 | 14.00 | 232.25 | 21.50 | 15.17 | 0.96× |
| `line.intersects.second` | 256 | 256 | 5 | 14.71 | 14.29 | 234.88 | 21.04 | 10.58 | 0.97× |
| `segment.bbox.small` | 256 | 256 | 16 | 0.6349 | 0.6361 | 1.60 | 0.2750 | 0.7069 | 1.00× |
| `segment.intersects.small` | 256 | 256 | 15 | 0.7319 | 0.7503 | 3.55 | 0.9437 | 5.86 | 1.03× |
| `line.intersects.small` | 256 | 256 | 5 | 2.64 | 2.62 | 230.43 | 21.12 | 10.35 | 0.99× |
| `crop.small` | 256 | 256 | 5 | 8.13 | 8.42 | 261.16 | 278.30 | 49.00 | 1.03× |
| `crop.offsets.small` | 256 | 256 | 5 | 12.03 | 12.26 | 300.94 | 311.95 | 45.99 | 1.02× |
| `line.bbox.rotated` | 256 | 256 | 81 | 0.9459 | 0.9879 | 2.18 | 0.4472 | — | 1.04× |
| `segment.bbox.rotated` | 256 | 256 | 223 | 2.27 | 2.26 | 3.12 | 1.49 | 2.83 | 0.99× |
| `segment.intersects.rotated` | 256 | 256 | 90 | 4.85 | 4.94 | 33.94 | 260.76 | 30.59 | 1.02× |
| `line.intersects.rotated` | 256 | 256 | 19 | 4.07 | 4.15 | 107.04 | 1027.94 | 56.54 | 1.02× |
| `crop.rotated` | 256 | 256 | 21 | 32.13 | 32.82 | 236.18 | 2002.58 | 306.72 | 1.02× |
| `crop.offsets.rotated` | 256 | 256 | 21 | 47.51 | 49.25 | 386.57 | 2089.08 | 288.75 | 1.04× |
| `line.bbox.concave` | 256 | 256 | 94 | 1.01 | 1.07 | 2.22 | 0.4939 | — | 1.06× |
| `segment.bbox.concave` | 256 | 256 | 1,161 | 5.19 | 5.33 | 8.95 | 3.51 | 12.08 | 1.03× |
| `segment.intersects.concave` | 256 | 256 | 1,065 | 22.63 | 23.29 | 91.46 | 344.26 | 303.35 | 1.03× |
| `line.intersects.concave` | 256 | 256 | 79 | 4.87 | 4.87 | 141.34 | 335.29 | 580.72 | 1.00× |
| `crop.concave` | 256 | 256 | 98 | 119.07 | 119.59 | 823.52 | 4629.50 | 701.06 | 1.00× |
| `crop.offsets.concave` | 256 | 256 | 98 | 195.07 | 195.42 | 1474.00 | 5295.25 | 649.50 | 1.00× |
| `line.bbox.large` | 256 | 256 | 173 | 1.41 | 1.39 | 2.68 | 0.7726 | — | 0.99× |
| `segment.bbox.large` | 256 | 256 | 12,083 | 27.59 | 27.80 | 72.38 | 29.04 | 121.10 | 1.01× |
| `segment.intersects.large` | 256 | 256 | 12,082 | 32.17 | 32.24 | 710.08 | 414.22 | 3602.83 | 1.00× |
| `line.intersects.large` | 256 | 256 | 173 | 6.27 | 6.49 | 184.84 | 24.54 | 6621.67 | 1.04× |
| `crop.large` | 256 | 256 | 276 | 427.44 | 429.17 | 2191.62 | 9746.67 | 1847.50 | 1.00× |
| `crop.offsets.large` | 256 | 256 | 276 | 643.97 | 665.42 | 3946.58 | 11729.29 | 1688.04 | 1.03× |
| `line.intersects.64` | 256 | 256 | 629 | 227.90 | 230.31 | 14288.88 | 1344.35 | 1078.33 | 1.01× |
| `segment.bbox.small.48` | 256 | 256 | 1,386 | 42.02 | 42.35 | 88.61 | 20.32 | 46.14 | 1.01× |
| `segment.intersects.small.48` | 256 | 256 | 1,301 | 54.62 | 54.59 | 269.45 | 88.35 | 481.57 | 1.00× |
| `segment.bbox.rotated.48` | 256 | 256 | 14,471 | 137.33 | 135.88 | 181.05 | 84.80 | 185.69 | 0.99× |
| `segment.intersects.rotated.48` | 256 | 256 | 6,643 | 397.70 | 391.89 | 2095.17 | 15708.62 | 2777.00 | 0.99× |
| `project.1` | 256 | 256 | 1 | 13.35 | 13.80 | 85.86 | 29.66 | 20.39 | 1.03× |
| `project.5` | 256 | 256 | 5 | 19.47 | 19.21 | 178.87 | 39.89 | 21.44 | 0.99× |
| `project.all` | 256 | 256 | 65 | 41.48 | 41.08 | 445.10 | 217.82 | 29.97 | 0.99× |
| `line.build` | 64 | 2,048 | 64 | 329.10 | 327.15 | 246.10 | 693.72 | 5376.00 | 0.99× |
| `line.construct` | 64 | 2,048 | 64 | 108.32 | 112.50 | 244.49 | 608.25 | — | 1.04× |
| `line.index` | 64 | 2,048 | 64 | 115.05 | 117.04 | 1.53 | 1.34 | — | 1.02× |
| `segment.build` | 64 | 2,048 | 131,072 | 18995.21 | 19360.67 | 23736.38 | 13004.71 | — | 1.02× |
| `segment.index` | 64 | 2,048 | 131,072 | 2786.54 | 2683.25 | 9773.00 | 7402.38 | — | 0.96× |
| `line.bbox.small` | 64 | 2,048 | 17 | 0.5470 | 0.5585 | 1.55 | 0.2120 | — | 1.02× |
| `line.intersects.first` | 64 | 2,048 | 3 | 21.88 | 22.83 | 385.21 | 32.12 | 34.25 | 1.04× |
| `line.intersects.second` | 64 | 2,048 | 3 | 24.62 | 25.12 | 384.58 | 31.83 | 27.29 | 1.02× |
| `segment.bbox.small` | 64 | 2,048 | 48 | 0.9076 | 0.8834 | 1.93 | 0.5697 | 1.07 | 0.97× |
| `segment.intersects.small` | 64 | 2,048 | 48 | 0.9803 | 0.9885 | 4.77 | 2.07 | 13.85 | 1.01× |
| `line.intersects.small` | 64 | 2,048 | 3 | 0.9355 | 0.9587 | 382.44 | 31.79 | 26.65 | 1.02× |
| `crop.small` | 64 | 2,048 | 3 | 5.59 | 5.57 | 422.40 | 1232.12 | 177.84 | 1.00× |
| `crop.offsets.small` | 64 | 2,048 | 3 | 8.41 | 8.58 | 564.04 | 1375.25 | 171.20 | 1.02× |
| `line.bbox.rotated` | 64 | 2,048 | 20 | 0.5807 | 0.5659 | 1.55 | 0.2206 | — | 0.97× |
| `segment.bbox.rotated` | 64 | 2,048 | 480 | 3.74 | 3.60 | 4.40 | 3.20 | 5.19 | 0.96× |
| `segment.intersects.rotated` | 64 | 2,048 | 185 | 8.66 | 8.48 | 51.90 | 532.83 | 58.43 | 0.98× |
| `line.intersects.rotated` | 64 | 2,048 | 6 | 3.15 | 3.30 | 145.72 | 1575.83 | 107.28 | 1.05× |
| `crop.rotated` | 64 | 2,048 | 6 | 27.74 | 28.31 | 246.23 | 3962.50 | 579.59 | 1.02× |
| `crop.offsets.rotated` | 64 | 2,048 | 6 | 32.68 | 34.58 | 552.61 | 4262.62 | 571.68 | 1.06× |
| `line.bbox.concave` | 64 | 2,048 | 24 | 0.6186 | 0.6601 | 1.64 | 0.2319 | — | 1.07× |
| `segment.bbox.concave` | 64 | 2,048 | 2,363 | 8.64 | 8.00 | 16.41 | 10.10 | 24.46 | 0.93× |
| `segment.intersects.concave` | 64 | 2,048 | 2,036 | 40.68 | 40.25 | 136.24 | 887.72 | 562.72 | 0.99× |
| `line.intersects.concave` | 64 | 2,048 | 22 | 2.16 | 2.16 | 182.78 | 376.98 | 1088.21 | 1.00× |
| `crop.concave` | 64 | 2,048 | 30 | 59.97 | 60.40 | 588.70 | 9376.75 | 1408.06 | 1.01× |
| `crop.offsets.concave` | 64 | 2,048 | 30 | 84.11 | 84.11 | 2022.54 | 10940.25 | 1355.19 | 1.00× |
| `line.bbox.large` | 64 | 2,048 | 42 | 0.7498 | 0.7561 | 1.86 | 0.3149 | — | 1.01× |
| `segment.bbox.large` | 64 | 2,048 | 23,383 | 50.23 | 49.98 | 129.22 | 74.25 | 228.81 | 1.00× |
| `segment.intersects.large` | 64 | 2,048 | 23,383 | 52.54 | 51.65 | 1319.31 | 734.42 | 7356.00 | 0.98× |
| `line.intersects.large` | 64 | 2,048 | 42 | 2.06 | 2.04 | 273.63 | 28.44 | 13412.79 | 0.99× |
| `crop.large` | 64 | 2,048 | 67 | 287.16 | 284.31 | 1517.92 | 18652.92 | 2919.33 | 0.99× |
| `crop.offsets.large` | 64 | 2,048 | 67 | 350.88 | 350.58 | 4798.08 | 21785.71 | 2736.42 | 1.00× |
| `line.intersects.64` | 64 | 2,048 | 158 | 74.91 | 75.09 | 26646.62 | 2129.21 | 1360.48 | 1.00× |
| `segment.bbox.small.48` | 64 | 2,048 | 1,794 | 45.45 | 44.13 | 92.36 | 29.70 | 51.41 | 0.97× |
| `segment.intersects.small.48` | 64 | 2,048 | 1,793 | 49.96 | 48.93 | 210.23 | 92.26 | 557.43 | 0.98× |
| `segment.bbox.rotated.48` | 64 | 2,048 | 22,984 | 198.86 | 184.63 | 233.19 | 167.18 | 269.05 | 0.93× |
| `segment.intersects.rotated.48` | 64 | 2,048 | 9,241 | 470.32 | 443.02 | 2649.75 | 25336.29 | 3329.21 | 0.94× |
| `project.1` | 64 | 2,048 | 1 | 6.79 | 7.18 | 172.04 | 28.58 | 31.94 | 1.06× |
| `project.5` | 64 | 2,048 | 5 | 11.61 | 11.75 | 413.71 | 77.73 | 33.19 | 1.01× |
| `project.all` | 64 | 2,048 | 15 | 16.15 | 16.69 | 761.68 | 243.41 | 33.52 | 1.03× |
| `return.1` | 64 | 2,048 | 1 | 12.32 | 12.89 | 412.46 | 65.21 | 325.02 | 1.05× |
| `return.5` | 64 | 2,048 | 5 | 23.81 | 24.40 | 735.58 | 110.08 | 320.59 | 1.02× |
| `return.all` | 64 | 2,048 | 64 | 45.63 | 47.02 | 2916.75 | 812.43 | 327.12 | 1.03× |

<!-- benchmark:end -->
