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

For a batch of at least 256 plain two-point lines, STRtree can snapshot the endpoints directly. The [segment index](../src/notshapely/include/segment_blocks.hpp) compares the average segment span (the larger of the X and Y changes) with the longest side of the dataset's bounds divided by the square root of the segment count. Above this threshold, each segment has its own box. Shorter segments can share a box with up to three adjoining segments. A gap starts a new group. The index packs the boxes in [Hilbert order](../src/notshapely/include/hilbert_order.hpp). A rectangular query that covers a whole node can collect all its descendants directly. Each candidate still refers to an input row and retains its own Z coordinates. Mixed geometry types and inputs with extra metadata use the general snapshot path. [Tree tests](../tests/test_tree.py) check both forms.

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
| `line.build` | 256 | 256 | 256 | 213.87 | 383.62 | 165.69 | 368.31 | 3359.58 | 1.79× |
| `line.construct` | 256 | 256 | 256 | 92.17 | 260.63 | 161.98 | 315.74 | — | 2.83× |
| `line.index` | 256 | 256 | 256 | 88.97 | 88.99 | 4.72 | 6.52 | — | 1.00× |
| `segment.build` | 256 | 256 | 65,536 | 10817.42 | 17786.46 | 11629.92 | 6345.38 | — | 1.64× |
| `segment.index` | 256 | 256 | 65,536 | 3045.25 | 10162.50 | 4491.75 | 3431.83 | — | 3.34× |
| `line.bbox.small` | 256 | 256 | 69 | 0.9364 | 0.9159 | 2.21 | 0.4153 | — | 0.98× |
| `line.intersects.first` | 256 | 256 | 5 | 15.08 | 18.33 | 234.71 | 21.21 | 14.42 | 1.22× |
| `line.intersects.second` | 256 | 256 | 5 | 15.67 | 16.04 | 234.50 | 20.83 | 11.08 | 1.02× |
| `segment.bbox.small` | 256 | 256 | 16 | 0.6844 | 0.7044 | 1.67 | 0.2762 | 0.7239 | 1.03× |
| `segment.intersects.small` | 256 | 256 | 15 | 0.8239 | 0.9352 | 3.70 | 0.9340 | 5.97 | 1.14× |
| `line.intersects.small` | 256 | 256 | 5 | 3.28 | 3.64 | 245.18 | 21.31 | 10.48 | 1.11× |
| `crop.small` | 256 | 256 | 5 | 13.34 | 13.82 | 272.31 | 293.21 | 50.40 | 1.04× |
| `crop.offsets.small` | 256 | 256 | 5 | 17.94 | 18.41 | 325.97 | 311.30 | 47.02 | 1.03× |
| `line.bbox.rotated` | 256 | 256 | 81 | 0.9926 | 0.9723 | 2.37 | 0.4517 | — | 0.98× |
| `segment.bbox.rotated` | 256 | 256 | 223 | 2.68 | 2.75 | 3.44 | 1.48 | 2.87 | 1.03× |
| `segment.intersects.rotated` | 256 | 256 | 90 | 5.18 | 25.65 | 35.59 | 254.85 | 30.79 | 4.95× |
| `line.intersects.rotated` | 256 | 256 | 19 | 5.08 | 14.09 | 116.26 | 1005.72 | 56.62 | 2.77× |
| `crop.rotated` | 256 | 256 | 21 | 43.14 | 51.02 | 258.95 | 2004.58 | 303.99 | 1.18× |
| `crop.offsets.rotated` | 256 | 256 | 21 | 60.12 | 69.86 | 414.22 | 2141.29 | 290.97 | 1.16× |
| `line.bbox.concave` | 256 | 256 | 94 | 1.07 | 1.01 | 2.30 | 0.5011 | — | 0.95× |
| `segment.bbox.concave` | 256 | 256 | 1,161 | 5.94 | 6.57 | 9.41 | 3.58 | 11.92 | 1.11× |
| `segment.intersects.concave` | 256 | 256 | 1,065 | 29.88 | 134.47 | 95.44 | 338.67 | 315.27 | 4.50× |
| `line.intersects.concave` | 256 | 256 | 79 | 6.14 | 14.30 | 151.30 | 331.27 | 614.91 | 2.33× |
| `crop.concave` | 256 | 256 | 98 | 154.37 | 151.39 | 872.83 | 4595.08 | 756.38 | 0.98× |
| `crop.offsets.concave` | 256 | 256 | 98 | 241.36 | 236.51 | 1559.38 | 5374.79 | 679.30 | 0.98× |
| `line.bbox.large` | 256 | 256 | 173 | 1.43 | 1.34 | 2.59 | 0.7671 | — | 0.94× |
| `segment.bbox.large` | 256 | 256 | 12,083 | 27.15 | 51.09 | 71.86 | 28.92 | 129.20 | 1.88× |
| `segment.intersects.large` | 256 | 256 | 12,082 | 35.62 | 79.78 | 692.40 | 405.57 | 3642.33 | 2.24× |
| `line.intersects.large` | 256 | 256 | 173 | 7.58 | 8.95 | 179.86 | 24.19 | 7083.21 | 1.18× |
| `crop.large` | 256 | 256 | 276 | 510.67 | 500.07 | 2185.42 | 9472.83 | 1998.42 | 0.98× |
| `crop.offsets.large` | 256 | 256 | 276 | 767.22 | 770.47 | 4003.50 | 11612.21 | 1700.58 | 1.00× |
| `line.intersects.64` | 256 | 256 | 629 | 278.87 | 281.77 | 14853.21 | 1328.23 | 1164.52 | 1.01× |
| `segment.bbox.small.48` | 256 | 256 | 1,386 | 46.77 | 43.39 | 96.49 | 20.64 | 50.55 | 0.93× |
| `segment.intersects.small.48` | 256 | 256 | 1,301 | 60.42 | 74.50 | 277.12 | 88.91 | 536.68 | 1.23× |
| `segment.bbox.rotated.48` | 256 | 256 | 14,471 | 168.57 | 165.14 | 200.66 | 85.00 | 203.69 | 0.98× |
| `segment.intersects.rotated.48` | 256 | 256 | 6,643 | 438.08 | 1908.04 | 2240.54 | 15750.42 | 2825.54 | 4.36× |
| `project.1` | 256 | 256 | 1 | 14.48 | 17.06 | 91.75 | 29.73 | 20.65 | 1.18× |
| `project.5` | 256 | 256 | 5 | 20.23 | 23.70 | 189.65 | 40.19 | 21.76 | 1.17× |
| `project.all` | 256 | 256 | 65 | 43.24 | 49.50 | 478.27 | 219.96 | 30.75 | 1.14× |
| `line.build` | 64 | 2,048 | 64 | 298.78 | 693.98 | 245.51 | 686.33 | 5678.21 | 2.32× |
| `line.construct` | 64 | 2,048 | 64 | 114.30 | 487.84 | 242.17 | 611.00 | — | 4.27× |
| `line.index` | 64 | 2,048 | 64 | 119.62 | 112.19 | 1.50 | 1.32 | — | 0.94× |
| `segment.build` | 64 | 2,048 | 131,072 | 24729.96 | 39686.00 | 23953.04 | 12965.04 | — | 1.60× |
| `segment.index` | 64 | 2,048 | 131,072 | 3213.04 | 18720.71 | 9900.50 | 7452.00 | — | 5.83× |
| `line.bbox.small` | 64 | 2,048 | 17 | 0.5768 | 0.5794 | 1.59 | 0.2064 | — | 1.00× |
| `line.intersects.first` | 64 | 2,048 | 3 | 24.08 | 29.62 | 384.08 | 32.25 | 45.38 | 1.23× |
| `line.intersects.second` | 64 | 2,048 | 3 | 27.62 | 60.54 | 381.21 | 31.88 | 27.08 | 2.19× |
| `segment.bbox.small` | 64 | 2,048 | 48 | 0.9933 | 0.9840 | 1.97 | 0.5640 | 1.06 | 0.99× |
| `segment.intersects.small` | 64 | 2,048 | 48 | 1.07 | 1.18 | 4.84 | 2.06 | 13.79 | 1.09× |
| `line.intersects.small` | 64 | 2,048 | 3 | 1.11 | 2.58 | 384.16 | 32.93 | 27.05 | 2.33× |
| `crop.small` | 64 | 2,048 | 3 | 9.79 | 11.61 | 430.41 | 1292.38 | 176.82 | 1.19× |
| `crop.offsets.small` | 64 | 2,048 | 3 | 12.93 | 17.33 | 568.96 | 1374.31 | 172.96 | 1.34× |
| `line.bbox.rotated` | 64 | 2,048 | 20 | 0.5910 | 0.6167 | 1.58 | 0.2032 | — | 1.04× |
| `segment.bbox.rotated` | 64 | 2,048 | 480 | 4.41 | 5.03 | 4.46 | 3.21 | 5.38 | 1.14× |
| `segment.intersects.rotated` | 64 | 2,048 | 185 | 8.84 | 53.26 | 52.05 | 535.35 | 58.67 | 6.02× |
| `line.intersects.rotated` | 64 | 2,048 | 6 | 3.40 | 18.21 | 147.96 | 1588.67 | 108.31 | 5.36× |
| `crop.rotated` | 64 | 2,048 | 6 | 34.95 | 50.45 | 253.05 | 4059.58 | 569.92 | 1.44× |
| `crop.offsets.rotated` | 64 | 2,048 | 6 | 40.88 | 61.31 | 564.27 | 4322.83 | 573.14 | 1.50× |
| `line.bbox.concave` | 64 | 2,048 | 24 | 0.6756 | 0.6605 | 1.67 | 0.2133 | — | 0.98× |
| `segment.bbox.concave` | 64 | 2,048 | 2,363 | 9.25 | 13.43 | 16.44 | 9.98 | 23.72 | 1.45× |
| `segment.intersects.concave` | 64 | 2,048 | 2,036 | 45.42 | 269.52 | 135.96 | 887.72 | 577.34 | 5.93× |
| `line.intersects.concave` | 64 | 2,048 | 22 | 2.67 | 11.00 | 183.36 | 383.49 | 1138.48 | 4.12× |
| `crop.concave` | 64 | 2,048 | 30 | 74.48 | 84.71 | 597.08 | 9708.83 | 1419.79 | 1.14× |
| `crop.offsets.concave` | 64 | 2,048 | 30 | 103.76 | 138.95 | 2110.83 | 11317.12 | 1359.96 | 1.34× |
| `line.bbox.large` | 64 | 2,048 | 42 | 0.7977 | 0.7872 | 1.86 | 0.2798 | — | 0.99× |
| `segment.bbox.large` | 64 | 2,048 | 23,383 | 51.20 | 97.02 | 131.20 | 74.42 | 232.69 | 1.90× |
| `segment.intersects.large` | 64 | 2,048 | 23,383 | 53.14 | 121.91 | 1336.62 | 741.67 | 7593.83 | 2.29× |
| `line.intersects.large` | 64 | 2,048 | 42 | 2.19 | 6.28 | 273.82 | 29.29 | 13527.33 | 2.86× |
| `crop.large` | 64 | 2,048 | 67 | 340.92 | 363.77 | 1517.17 | 18639.92 | 2912.58 | 1.07× |
| `crop.offsets.large` | 64 | 2,048 | 67 | 406.80 | 487.47 | 4892.75 | 21647.92 | 2809.12 | 1.20× |
| `line.intersects.64` | 64 | 2,048 | 158 | 90.01 | 199.85 | 26570.17 | 2321.00 | 1381.17 | 2.22× |
| `segment.bbox.small.48` | 64 | 2,048 | 1,794 | 49.53 | 48.48 | 91.51 | 30.44 | 52.93 | 0.98× |
| `segment.intersects.small.48` | 64 | 2,048 | 1,793 | 53.24 | 57.85 | 204.61 | 91.67 | 576.81 | 1.09× |
| `segment.bbox.rotated.48` | 64 | 2,048 | 22,984 | 233.07 | 262.41 | 231.77 | 164.25 | 270.02 | 1.13× |
| `segment.intersects.rotated.48` | 64 | 2,048 | 9,241 | 484.70 | 2655.08 | 2543.08 | 25783.25 | 3309.46 | 5.48× |
| `project.1` | 64 | 2,048 | 1 | 7.65 | 16.37 | 171.03 | 28.68 | 31.97 | 2.14× |
| `project.5` | 64 | 2,048 | 5 | 12.27 | 23.30 | 412.06 | 79.29 | 32.39 | 1.90× |
| `project.all` | 64 | 2,048 | 15 | 17.11 | 33.11 | 727.46 | 251.73 | 33.47 | 1.94× |
| `return.1` | 64 | 2,048 | 1 | 12.91 | 35.97 | 409.42 | 63.32 | 327.97 | 2.79× |
| `return.5` | 64 | 2,048 | 5 | 23.83 | 50.03 | 717.78 | 108.75 | 324.05 | 2.10× |
| `return.all` | 64 | 2,048 | 64 | 46.64 | 97.11 | 2978.75 | 820.38 | 329.16 | 2.08× |

<!-- benchmark:end -->
