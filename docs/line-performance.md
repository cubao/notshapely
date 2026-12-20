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

For long lines, the first distance or projection can scan the coordinates. Repeated calls can reuse a [hierarchy of bounding boxes](../src/notshapely/include/line_index.hpp) over consecutive groups of 16 segments. Nearest queries visit the closest child first and retain ties. Clipping visits the groups in source order. When most groups overlap the center of the line's bounds, queries fall back to a scan.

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
| `line.build` | 256 | 256 | 256 | 209.69 | 208.56 | 159.65 | 357.58 | 3300.92 | 0.99× |
| `line.construct` | 256 | 256 | 256 | 87.42 | 87.67 | 153.38 | 311.78 | — | 1.00× |
| `line.index` | 256 | 256 | 256 | 88.37 | 88.65 | 4.55 | 6.35 | — | 1.00× |
| `segment.build` | 256 | 256 | 65,536 | 10578.21 | 10799.92 | 11271.75 | 5934.67 | — | 1.02× |
| `segment.index` | 256 | 256 | 65,536 | 2781.17 | 2827.71 | 4367.88 | 3196.62 | — | 1.02× |
| `line.bbox.small` | 256 | 256 | 69 | 0.9214 | 0.9343 | 2.08 | 0.4089 | — | 1.01× |
| `line.intersects.first` | 256 | 256 | 5 | 15.71 | 14.92 | 231.29 | 21.12 | 13.96 | 0.95× |
| `line.intersects.second` | 256 | 256 | 5 | 14.96 | 15.54 | 230.25 | 20.79 | 10.71 | 1.04× |
| `segment.bbox.small` | 256 | 256 | 16 | 0.6787 | 0.6791 | 1.61 | 0.2723 | 0.7133 | 1.00× |
| `segment.intersects.small` | 256 | 256 | 15 | 0.7703 | 0.7941 | 3.56 | 0.9274 | 5.83 | 1.03× |
| `line.intersects.small` | 256 | 256 | 5 | 3.12 | 3.14 | 231.53 | 20.72 | 10.21 | 1.01× |
| `crop.small` | 256 | 256 | 5 | 9.15 | 13.39 | 263.88 | 269.94 | 49.31 | 1.46× |
| `crop.offsets.small` | 256 | 256 | 5 | 13.34 | 17.84 | 302.96 | 307.57 | 46.17 | 1.34× |
| `line.bbox.rotated` | 256 | 256 | 81 | 0.9685 | 0.9553 | 2.09 | 0.4444 | — | 0.99× |
| `segment.bbox.rotated` | 256 | 256 | 223 | 2.67 | 2.67 | 3.09 | 1.47 | 2.82 | 1.00× |
| `segment.intersects.rotated` | 256 | 256 | 90 | 5.16 | 5.17 | 33.38 | 252.73 | 30.39 | 1.00× |
| `line.intersects.rotated` | 256 | 256 | 19 | 4.90 | 4.92 | 104.70 | 972.18 | 55.87 | 1.00× |
| `crop.rotated` | 256 | 256 | 21 | 35.76 | 41.12 | 234.17 | 1927.75 | 307.53 | 1.15× |
| `crop.offsets.rotated` | 256 | 256 | 21 | 52.49 | 57.55 | 375.51 | 2079.75 | 293.46 | 1.10× |
| `line.bbox.concave` | 256 | 256 | 94 | 0.9976 | 1.00 | 2.16 | 0.4856 | — | 1.01× |
| `segment.bbox.concave` | 256 | 256 | 1,161 | 5.43 | 5.49 | 8.71 | 3.47 | 11.78 | 1.01× |
| `segment.intersects.concave` | 256 | 256 | 1,065 | 26.69 | 26.47 | 89.86 | 336.22 | 303.67 | 0.99× |
| `line.intersects.concave` | 256 | 256 | 79 | 5.67 | 5.62 | 137.34 | 327.97 | 580.90 | 0.99× |
| `crop.concave` | 256 | 256 | 98 | 134.73 | 143.48 | 801.64 | 4462.33 | 716.92 | 1.06× |
| `crop.offsets.concave` | 256 | 256 | 98 | 210.93 | 220.33 | 1427.71 | 5127.96 | 653.88 | 1.04× |
| `line.bbox.large` | 256 | 256 | 173 | 1.34 | 1.35 | 2.59 | 0.7674 | — | 1.01× |
| `segment.bbox.large` | 256 | 256 | 12,083 | 26.25 | 25.95 | 71.67 | 28.74 | 123.55 | 0.99× |
| `segment.intersects.large` | 256 | 256 | 12,082 | 31.99 | 32.09 | 695.10 | 405.90 | 3566.62 | 1.00× |
| `line.intersects.large` | 256 | 256 | 173 | 6.92 | 6.98 | 179.25 | 23.88 | 6624.58 | 1.01× |
| `crop.large` | 256 | 256 | 276 | 488.48 | 493.98 | 2172.17 | 9436.29 | 1892.33 | 1.01× |
| `crop.offsets.large` | 256 | 256 | 276 | 723.65 | 732.22 | 3970.46 | 11459.79 | 1712.25 | 1.01× |
| `line.intersects.64` | 256 | 256 | 629 | 261.15 | 259.16 | 14246.04 | 1296.85 | 1077.29 | 0.99× |
| `segment.bbox.small.48` | 256 | 256 | 1,386 | 44.53 | 43.88 | 87.05 | 20.21 | 46.04 | 0.99× |
| `segment.intersects.small.48` | 256 | 256 | 1,301 | 56.77 | 57.04 | 268.32 | 88.59 | 483.02 | 1.00× |
| `segment.bbox.rotated.48` | 256 | 256 | 14,471 | 157.28 | 158.69 | 180.65 | 84.09 | 182.01 | 1.01× |
| `segment.intersects.rotated.48` | 256 | 256 | 6,643 | 427.77 | 443.52 | 2098.58 | 15525.08 | 2690.92 | 1.04× |
| `project.1` | 256 | 256 | 1 | 14.38 | 14.08 | 85.96 | 28.55 | 20.26 | 0.98× |
| `project.5` | 256 | 256 | 5 | 19.89 | 19.67 | 172.87 | 39.03 | 21.21 | 0.99× |
| `project.all` | 256 | 256 | 65 | 42.68 | 42.49 | 417.45 | 210.86 | 29.52 | 1.00× |
| `line.build` | 64 | 2,048 | 64 | 282.06 | 292.15 | 245.19 | 688.74 | 5389.12 | 1.04× |
| `line.construct` | 64 | 2,048 | 64 | 108.08 | 109.58 | 249.42 | 607.45 | — | 1.01× |
| `line.index` | 64 | 2,048 | 64 | 114.93 | 114.93 | 1.56 | 1.33 | — | 1.00× |
| `segment.build` | 64 | 2,048 | 131,072 | 21244.08 | 21443.08 | 23625.25 | 12658.25 | — | 1.01× |
| `segment.index` | 64 | 2,048 | 131,072 | 3053.38 | 3112.42 | 9883.71 | 7374.50 | — | 1.02× |
| `line.bbox.small` | 64 | 2,048 | 17 | 0.5581 | 0.5602 | 1.56 | 0.2004 | — | 1.00× |
| `line.intersects.first` | 64 | 2,048 | 3 | 24.17 | 23.58 | 383.33 | 32.04 | 34.21 | 0.98× |
| `line.intersects.second` | 64 | 2,048 | 3 | 27.42 | 27.96 | 381.25 | 31.79 | 27.42 | 1.02× |
| `segment.bbox.small` | 64 | 2,048 | 48 | 0.9924 | 0.9803 | 1.96 | 0.5654 | 1.05 | 0.99× |
| `segment.intersects.small` | 64 | 2,048 | 48 | 1.06 | 1.06 | 4.82 | 2.09 | 13.74 | 1.00× |
| `line.intersects.small` | 64 | 2,048 | 3 | 1.09 | 1.08 | 383.32 | 31.83 | 26.59 | 0.99× |
| `crop.small` | 64 | 2,048 | 3 | 6.13 | 9.68 | 422.30 | 1227.65 | 176.31 | 1.58× |
| `crop.offsets.small` | 64 | 2,048 | 3 | 9.08 | 13.05 | 564.20 | 1365.27 | 170.44 | 1.44× |
| `line.bbox.rotated` | 64 | 2,048 | 20 | 0.6012 | 0.5876 | 1.54 | 0.2119 | — | 0.98× |
| `segment.bbox.rotated` | 64 | 2,048 | 480 | 4.48 | 4.47 | 4.42 | 3.19 | 5.15 | 1.00× |
| `segment.intersects.rotated` | 64 | 2,048 | 185 | 8.78 | 9.03 | 51.89 | 530.31 | 58.07 | 1.03× |
| `line.intersects.rotated` | 64 | 2,048 | 6 | 3.19 | 3.28 | 141.81 | 1552.67 | 107.14 | 1.03× |
| `crop.rotated` | 64 | 2,048 | 6 | 30.07 | 34.07 | 247.02 | 3971.92 | 561.73 | 1.13× |
| `crop.offsets.rotated` | 64 | 2,048 | 6 | 35.38 | 40.02 | 538.79 | 4257.75 | 556.48 | 1.13× |
| `line.bbox.concave` | 64 | 2,048 | 24 | 0.6289 | 0.6440 | 1.61 | 0.2030 | — | 1.02× |
| `segment.bbox.concave` | 64 | 2,048 | 2,363 | 9.34 | 9.26 | 16.17 | 9.64 | 23.51 | 0.99× |
| `segment.intersects.concave` | 64 | 2,048 | 2,036 | 42.85 | 42.84 | 135.31 | 874.22 | 560.00 | 1.00× |
| `line.intersects.concave` | 64 | 2,048 | 22 | 2.43 | 2.41 | 173.27 | 375.87 | 1094.31 | 0.99× |
| `crop.concave` | 64 | 2,048 | 30 | 66.94 | 72.04 | 560.06 | 9362.42 | 1390.98 | 1.08× |
| `crop.offsets.concave` | 64 | 2,048 | 30 | 94.56 | 100.16 | 1927.92 | 10745.71 | 1340.35 | 1.06× |
| `line.bbox.large` | 64 | 2,048 | 42 | 0.7691 | 0.7878 | 1.79 | 0.2631 | — | 1.02× |
| `segment.bbox.large` | 64 | 2,048 | 23,383 | 51.39 | 52.87 | 126.58 | 73.64 | 224.13 | 1.03× |
| `segment.intersects.large` | 64 | 2,048 | 23,383 | 52.62 | 53.79 | 1299.81 | 733.99 | 7290.04 | 1.02× |
| `line.intersects.large` | 64 | 2,048 | 42 | 2.20 | 2.19 | 273.15 | 27.72 | 13432.71 | 1.00× |
| `crop.large` | 64 | 2,048 | 67 | 335.60 | 341.79 | 1504.12 | 18544.71 | 2922.25 | 1.02× |
| `crop.offsets.large` | 64 | 2,048 | 67 | 402.40 | 416.85 | 4649.50 | 21591.42 | 2756.12 | 1.04× |
| `line.intersects.64` | 64 | 2,048 | 158 | 88.81 | 88.32 | 26509.67 | 2134.67 | 1340.35 | 0.99× |
| `segment.bbox.small.48` | 64 | 2,048 | 1,794 | 50.71 | 49.08 | 91.36 | 28.67 | 50.32 | 0.97× |
| `segment.intersects.small.48` | 64 | 2,048 | 1,793 | 54.14 | 52.84 | 204.33 | 91.68 | 567.31 | 0.98× |
| `segment.bbox.rotated.48` | 64 | 2,048 | 22,984 | 233.81 | 232.75 | 233.68 | 165.61 | 267.93 | 1.00× |
| `segment.intersects.rotated.48` | 64 | 2,048 | 9,241 | 474.98 | 485.14 | 2512.12 | 24915.29 | 3328.83 | 1.02× |
| `project.1` | 64 | 2,048 | 1 | 7.47 | 7.34 | 167.28 | 28.24 | 32.06 | 0.98× |
| `project.5` | 64 | 2,048 | 5 | 11.89 | 11.65 | 394.25 | 77.94 | 32.22 | 0.98× |
| `project.all` | 64 | 2,048 | 15 | 16.90 | 16.64 | 695.67 | 240.90 | 33.46 | 0.98× |
| `return.1` | 64 | 2,048 | 1 | 13.03 | 13.19 | 403.13 | 63.91 | 323.57 | 1.01× |
| `return.5` | 64 | 2,048 | 5 | 23.84 | 24.20 | 709.15 | 109.03 | 318.96 | 1.01× |
| `return.all` | 64 | 2,048 | 64 | 45.89 | 47.43 | 2833.33 | 812.28 | 326.64 | 1.03× |

<!-- benchmark:end -->
