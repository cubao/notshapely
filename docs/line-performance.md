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
| `line.build` | 256 | 256 | 256 | 208.58 | 212.69 | 160.00 | 359.83 | 3384.79 | 1.02× |
| `line.construct` | 256 | 256 | 256 | 88.51 | 90.33 | 154.32 | 312.68 | — | 1.02× |
| `line.index` | 256 | 256 | 256 | 89.66 | 89.34 | 4.57 | 6.42 | — | 1.00× |
| `segment.build` | 256 | 256 | 65,536 | 10513.17 | 11357.12 | 11397.71 | 6139.21 | — | 1.08× |
| `segment.index` | 256 | 256 | 65,536 | 2791.96 | 2833.58 | 4429.33 | 3219.83 | — | 1.01× |
| `line.bbox.small` | 256 | 256 | 69 | 0.9454 | 0.9287 | 2.09 | 0.4070 | — | 0.98× |
| `line.intersects.first` | 256 | 256 | 5 | 16.00 | 15.17 | 232.46 | 21.21 | 15.33 | 0.95× |
| `line.intersects.second` | 256 | 256 | 5 | 15.46 | 15.67 | 234.12 | 20.88 | 10.75 | 1.01× |
| `segment.bbox.small` | 256 | 256 | 16 | 0.6644 | 0.6780 | 1.59 | 0.2749 | 0.7207 | 1.02× |
| `segment.intersects.small` | 256 | 256 | 15 | 0.7692 | 0.7993 | 3.55 | 0.9404 | 5.90 | 1.04× |
| `line.intersects.small` | 256 | 256 | 5 | 3.12 | 3.21 | 235.32 | 20.76 | 10.30 | 1.03× |
| `crop.small` | 256 | 256 | 5 | 9.20 | 13.62 | 266.30 | 279.54 | 49.54 | 1.48× |
| `crop.offsets.small` | 256 | 256 | 5 | 13.28 | 18.20 | 308.96 | 315.52 | 46.72 | 1.37× |
| `line.bbox.rotated` | 256 | 256 | 81 | 0.9898 | 0.9946 | 2.13 | 0.4563 | — | 1.00× |
| `segment.bbox.rotated` | 256 | 256 | 223 | 2.73 | 2.74 | 3.14 | 1.48 | 2.90 | 1.00× |
| `segment.intersects.rotated` | 256 | 256 | 90 | 5.11 | 5.33 | 34.61 | 257.12 | 30.59 | 1.04× |
| `line.intersects.rotated` | 256 | 256 | 19 | 4.90 | 5.06 | 108.85 | 989.79 | 56.37 | 1.03× |
| `crop.rotated` | 256 | 256 | 21 | 36.26 | 42.15 | 241.93 | 1938.83 | 304.21 | 1.16× |
| `crop.offsets.rotated` | 256 | 256 | 21 | 52.60 | 60.19 | 384.87 | 2100.00 | 294.56 | 1.14× |
| `line.bbox.concave` | 256 | 256 | 94 | 1.00 | 1.04 | 2.14 | 0.4860 | — | 1.04× |
| `segment.bbox.concave` | 256 | 256 | 1,161 | 5.45 | 5.68 | 8.67 | 3.44 | 12.74 | 1.04× |
| `segment.intersects.concave` | 256 | 256 | 1,065 | 26.84 | 28.16 | 91.56 | 337.24 | 304.46 | 1.05× |
| `line.intersects.concave` | 256 | 256 | 79 | 5.72 | 5.81 | 141.70 | 330.52 | 595.97 | 1.02× |
| `crop.concave` | 256 | 256 | 98 | 133.80 | 144.54 | 812.35 | 4472.21 | 724.69 | 1.08× |
| `crop.offsets.concave` | 256 | 256 | 98 | 211.99 | 221.79 | 1485.42 | 5122.67 | 659.91 | 1.05× |
| `line.bbox.large` | 256 | 256 | 173 | 1.35 | 1.35 | 2.72 | 0.7799 | — | 1.00× |
| `segment.bbox.large` | 256 | 256 | 12,083 | 26.72 | 26.59 | 71.10 | 28.44 | 122.51 | 1.00× |
| `segment.intersects.large` | 256 | 256 | 12,082 | 32.35 | 32.17 | 687.88 | 402.49 | 3524.33 | 0.99× |
| `line.intersects.large` | 256 | 256 | 173 | 7.13 | 7.03 | 178.48 | 23.68 | 6727.00 | 0.99× |
| `crop.large` | 256 | 256 | 276 | 481.92 | 501.85 | 2148.79 | 9449.92 | 1913.33 | 1.04× |
| `crop.offsets.large` | 256 | 256 | 276 | 733.82 | 769.31 | 3937.17 | 11439.00 | 1692.21 | 1.05× |
| `line.intersects.64` | 256 | 256 | 629 | 266.19 | 270.19 | 14379.38 | 1306.12 | 1090.60 | 1.02× |
| `segment.bbox.small.48` | 256 | 256 | 1,386 | 44.62 | 44.35 | 86.91 | 19.72 | 47.34 | 0.99× |
| `segment.intersects.small.48` | 256 | 256 | 1,301 | 58.62 | 56.83 | 267.38 | 86.90 | 490.59 | 0.97× |
| `segment.bbox.rotated.48` | 256 | 256 | 14,471 | 156.45 | 160.41 | 182.69 | 84.37 | 189.20 | 1.03× |
| `segment.intersects.rotated.48` | 256 | 256 | 6,643 | 427.89 | 466.16 | 2085.21 | 15356.12 | 2719.75 | 1.09× |
| `project.1` | 256 | 256 | 1 | 14.57 | 14.26 | 86.12 | 29.16 | 20.43 | 0.98× |
| `project.5` | 256 | 256 | 5 | 20.60 | 20.35 | 177.90 | 39.19 | 21.42 | 0.99× |
| `project.all` | 256 | 256 | 65 | 43.83 | 43.88 | 448.81 | 212.31 | 30.21 | 1.00× |
| `line.build` | 64 | 2,048 | 64 | 298.53 | 306.82 | 246.94 | 703.89 | 5383.62 | 1.03× |
| `line.construct` | 64 | 2,048 | 64 | 111.40 | 119.75 | 243.64 | 614.99 | — | 1.07× |
| `line.index` | 64 | 2,048 | 64 | 116.93 | 124.25 | 1.52 | 1.34 | — | 1.06× |
| `segment.build` | 64 | 2,048 | 131,072 | 21692.58 | 22800.17 | 23784.79 | 13315.88 | — | 1.05× |
| `segment.index` | 64 | 2,048 | 131,072 | 3122.71 | 3117.38 | 10437.25 | 7587.71 | — | 1.00× |
| `line.bbox.small` | 64 | 2,048 | 17 | 0.5593 | 0.5633 | 1.56 | 0.2111 | — | 1.01× |
| `line.intersects.first` | 64 | 2,048 | 3 | 24.79 | 23.71 | 384.08 | 33.08 | 36.58 | 0.96× |
| `line.intersects.second` | 64 | 2,048 | 3 | 27.38 | 27.83 | 381.17 | 31.83 | 27.92 | 1.02× |
| `segment.bbox.small` | 64 | 2,048 | 48 | 0.9841 | 0.9950 | 1.94 | 0.5721 | 1.06 | 1.01× |
| `segment.intersects.small` | 64 | 2,048 | 48 | 1.06 | 1.10 | 4.89 | 2.11 | 14.11 | 1.05× |
| `line.intersects.small` | 64 | 2,048 | 3 | 1.07 | 1.10 | 392.12 | 33.40 | 27.05 | 1.02× |
| `crop.small` | 64 | 2,048 | 3 | 6.03 | 9.67 | 436.01 | 1254.90 | 178.40 | 1.60× |
| `crop.offsets.small` | 64 | 2,048 | 3 | 8.89 | 12.81 | 567.33 | 1397.27 | 174.35 | 1.44× |
| `line.bbox.rotated` | 64 | 2,048 | 20 | 0.5897 | 0.5947 | 1.59 | 0.2058 | — | 1.01× |
| `segment.bbox.rotated` | 64 | 2,048 | 480 | 4.45 | 4.48 | 4.46 | 3.31 | 5.38 | 1.00× |
| `segment.intersects.rotated` | 64 | 2,048 | 185 | 8.69 | 8.83 | 52.15 | 542.72 | 59.54 | 1.02× |
| `line.intersects.rotated` | 64 | 2,048 | 6 | 3.20 | 3.24 | 150.52 | 1575.50 | 109.23 | 1.01× |
| `crop.rotated` | 64 | 2,048 | 6 | 30.55 | 33.92 | 253.17 | 3986.83 | 575.89 | 1.11× |
| `crop.offsets.rotated` | 64 | 2,048 | 6 | 35.74 | 39.18 | 550.49 | 4421.46 | 569.76 | 1.10× |
| `line.bbox.concave` | 64 | 2,048 | 24 | 0.6474 | 0.6338 | 1.64 | 0.2234 | — | 0.98× |
| `segment.bbox.concave` | 64 | 2,048 | 2,363 | 9.21 | 9.23 | 16.55 | 9.94 | 24.22 | 1.00× |
| `segment.intersects.concave` | 64 | 2,048 | 2,036 | 42.25 | 43.42 | 137.44 | 892.04 | 569.78 | 1.03× |
| `line.intersects.concave` | 64 | 2,048 | 22 | 2.41 | 2.44 | 175.63 | 376.71 | 1124.15 | 1.01× |
| `crop.concave` | 64 | 2,048 | 30 | 66.85 | 72.74 | 575.62 | 9504.42 | 1419.88 | 1.09× |
| `crop.offsets.concave` | 64 | 2,048 | 30 | 94.15 | 101.05 | 1979.54 | 11216.46 | 1370.27 | 1.07× |
| `line.bbox.large` | 64 | 2,048 | 42 | 0.7873 | 0.7963 | 1.86 | 0.2628 | — | 1.01× |
| `segment.bbox.large` | 64 | 2,048 | 23,383 | 51.22 | 51.34 | 126.82 | 74.74 | 232.12 | 1.00× |
| `segment.intersects.large` | 64 | 2,048 | 23,383 | 52.90 | 52.96 | 1306.21 | 725.74 | 7324.50 | 1.00× |
| `line.intersects.large` | 64 | 2,048 | 42 | 2.24 | 2.20 | 271.09 | 28.72 | 13676.04 | 0.98× |
| `crop.large` | 64 | 2,048 | 67 | 336.49 | 338.54 | 1551.75 | 18504.58 | 2935.42 | 1.01× |
| `crop.offsets.large` | 64 | 2,048 | 67 | 406.15 | 408.86 | 4974.54 | 21877.25 | 2781.83 | 1.01× |
| `line.intersects.64` | 64 | 2,048 | 158 | 90.66 | 87.57 | 26923.33 | 2265.17 | 1383.90 | 0.97× |
| `segment.bbox.small.48` | 64 | 2,048 | 1,794 | 48.88 | 48.78 | 92.07 | 29.79 | 51.73 | 1.00× |
| `segment.intersects.small.48` | 64 | 2,048 | 1,793 | 53.05 | 52.97 | 205.94 | 92.84 | 580.48 | 1.00× |
| `segment.bbox.rotated.48` | 64 | 2,048 | 22,984 | 234.87 | 234.29 | 233.68 | 167.99 | 270.10 | 1.00× |
| `segment.intersects.rotated.48` | 64 | 2,048 | 9,241 | 470.89 | 469.27 | 2546.75 | 25451.79 | 3344.12 | 1.00× |
| `project.1` | 64 | 2,048 | 1 | 7.35 | 7.41 | 168.67 | 28.57 | 31.77 | 1.01× |
| `project.5` | 64 | 2,048 | 5 | 11.96 | 11.70 | 423.96 | 77.96 | 32.34 | 0.98× |
| `project.all` | 64 | 2,048 | 15 | 17.20 | 16.65 | 762.26 | 243.77 | 33.61 | 0.97× |
| `return.1` | 64 | 2,048 | 1 | 13.07 | 13.17 | 403.91 | 63.55 | 328.30 | 1.01× |
| `return.5` | 64 | 2,048 | 5 | 24.09 | 25.20 | 741.42 | 108.96 | 325.37 | 1.05× |
| `return.all` | 64 | 2,048 | 64 | 47.24 | 49.41 | 2853.88 | 813.97 | 330.94 | 1.05× |

<!-- benchmark:end -->
