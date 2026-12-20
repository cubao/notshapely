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
| `line.build` | 256 | 256 | 256 | 243.78 | 449.58 | 175.96 | 430.69 | 3963.71 | 1.84× |
| `line.construct` | 256 | 256 | 256 | 100.29 | 295.18 | 172.23 | 370.64 | — | 2.94× |
| `line.index` | 256 | 256 | 256 | 101.37 | 102.95 | 4.97 | 7.33 | — | 1.02× |
| `segment.build` | 256 | 256 | 65,536 | 18046.54 | 25322.00 | 13358.58 | 7504.21 | — | 1.40× |
| `segment.index` | 256 | 256 | 65,536 | 3773.12 | 11966.38 | 5293.17 | 3825.08 | — | 3.17× |
| `line.bbox.small` | 256 | 256 | 69 | 1.02 | 0.9835 | 2.27 | 0.4663 | — | 0.96× |
| `line.intersects.first` | 256 | 256 | 5 | 17.42 | 20.33 | 254.29 | 23.75 | 48.00 | 1.17× |
| `line.intersects.second` | 256 | 256 | 5 | 17.00 | 17.67 | 254.75 | 23.21 | 12.62 | 1.04× |
| `segment.bbox.small` | 256 | 256 | 16 | 0.7307 | 0.7670 | 1.73 | 0.3097 | 0.8025 | 1.05× |
| `segment.intersects.small` | 256 | 256 | 15 | 0.8552 | 1.01 | 3.93 | 1.08 | 6.78 | 1.18× |
| `line.intersects.small` | 256 | 256 | 5 | 3.39 | 4.01 | 260.31 | 24.14 | 11.27 | 1.18× |
| `crop.small` | 256 | 256 | 5 | 14.90 | 15.25 | 290.82 | 310.54 | 52.48 | 1.02× |
| `crop.offsets.small` | 256 | 256 | 5 | 19.44 | 20.95 | 332.32 | 352.32 | 49.64 | 1.08× |
| `line.bbox.rotated` | 256 | 256 | 81 | 1.12 | 1.07 | 2.28 | 0.5024 | — | 0.95× |
| `segment.bbox.rotated` | 256 | 256 | 223 | 3.06 | 2.95 | 3.43 | 1.63 | 3.19 | 0.97× |
| `segment.intersects.rotated` | 256 | 256 | 90 | 5.78 | 28.37 | 38.05 | 281.35 | 33.65 | 4.91× |
| `line.intersects.rotated` | 256 | 256 | 19 | 5.59 | 15.46 | 122.69 | 1093.06 | 62.28 | 2.76× |
| `crop.rotated` | 256 | 256 | 21 | 47.97 | 56.83 | 260.93 | 2216.17 | 323.39 | 1.18× |
| `crop.offsets.rotated` | 256 | 256 | 21 | 65.26 | 78.01 | 422.52 | 2398.83 | 311.16 | 1.20× |
| `line.bbox.concave` | 256 | 256 | 94 | 1.14 | 1.12 | 2.42 | 0.5455 | — | 0.98× |
| `segment.bbox.concave` | 256 | 256 | 1,161 | 6.14 | 7.49 | 9.82 | 3.85 | 12.91 | 1.22× |
| `segment.intersects.concave` | 256 | 256 | 1,065 | 29.68 | 153.35 | 101.51 | 379.92 | 341.45 | 5.17× |
| `line.intersects.concave` | 256 | 256 | 79 | 6.37 | 15.92 | 155.51 | 369.05 | 658.62 | 2.50× |
| `crop.concave` | 256 | 256 | 98 | 160.33 | 173.38 | 938.04 | 5129.33 | 769.79 | 1.08× |
| `crop.offsets.concave` | 256 | 256 | 98 | 250.23 | 271.35 | 1692.46 | 5951.92 | 717.74 | 1.08× |
| `line.bbox.large` | 256 | 256 | 173 | 1.50 | 1.47 | 2.92 | 0.8830 | — | 0.98× |
| `segment.bbox.large` | 256 | 256 | 12,083 | 29.23 | 59.34 | 82.44 | 32.63 | 132.17 | 2.03× |
| `segment.intersects.large` | 256 | 256 | 12,082 | 35.81 | 85.14 | 758.46 | 458.57 | 4089.71 | 2.38× |
| `line.intersects.large` | 256 | 256 | 173 | 7.88 | 9.91 | 195.76 | 26.26 | 7685.46 | 1.26× |
| `crop.large` | 256 | 256 | 276 | 566.75 | 573.56 | 2585.54 | 10829.29 | 2079.08 | 1.01× |
| `crop.offsets.large` | 256 | 256 | 276 | 855.83 | 852.97 | 4728.71 | 13529.42 | 1908.04 | 1.00× |
| `line.intersects.64` | 256 | 256 | 629 | 288.96 | 307.94 | 16244.58 | 1438.92 | 1283.54 | 1.07× |
| `segment.bbox.small.48` | 256 | 256 | 1,386 | 50.19 | 47.55 | 99.90 | 22.50 | 51.10 | 0.95× |
| `segment.intersects.small.48` | 256 | 256 | 1,301 | 64.82 | 80.10 | 294.17 | 98.44 | 552.28 | 1.24× |
| `segment.bbox.rotated.48` | 256 | 256 | 14,471 | 180.62 | 182.58 | 230.41 | 93.54 | 201.18 | 1.01× |
| `segment.intersects.rotated.48` | 256 | 256 | 6,643 | 515.57 | 2097.96 | 3338.67 | 18820.21 | 3184.42 | 4.07× |
| `project.1` | 256 | 256 | 1 | 15.95 | 18.76 | 95.86 | 33.89 | 22.20 | 1.18× |
| `project.5` | 256 | 256 | 5 | 22.45 | 25.79 | 200.53 | 43.32 | 22.80 | 1.15× |
| `project.all` | 256 | 256 | 65 | 48.60 | 55.28 | 477.25 | 244.49 | 31.78 | 1.14× |
| `line.build` | 64 | 2,048 | 64 | 320.88 | 864.12 | 277.08 | 828.12 | 6965.00 | 2.69× |
| `line.construct` | 64 | 2,048 | 64 | 124.74 | 588.19 | 274.10 | 757.15 | — | 4.72× |
| `line.index` | 64 | 2,048 | 64 | 141.86 | 155.89 | 1.68 | 1.51 | — | 1.10× |
| `segment.build` | 64 | 2,048 | 131,072 | 37635.38 | 55127.21 | 28843.75 | 16280.17 | — | 1.46× |
| `segment.index` | 64 | 2,048 | 131,072 | 4186.46 | 22732.33 | 12579.58 | 9637.00 | — | 5.43× |
| `line.bbox.small` | 64 | 2,048 | 17 | 0.6092 | 0.6519 | 1.73 | 0.2506 | — | 1.07× |
| `line.intersects.first` | 64 | 2,048 | 3 | 33.12 | 39.62 | 440.42 | 40.17 | 69.29 | 1.20× |
| `line.intersects.second` | 64 | 2,048 | 3 | 30.04 | 83.79 | 424.67 | 36.88 | 31.62 | 2.79× |
| `segment.bbox.small` | 64 | 2,048 | 48 | 1.03 | 1.04 | 2.18 | 0.6769 | 1.15 | 1.01× |
| `segment.intersects.small` | 64 | 2,048 | 48 | 1.12 | 1.28 | 5.40 | 2.41 | 14.69 | 1.14× |
| `line.intersects.small` | 64 | 2,048 | 3 | 1.14 | 2.85 | 439.72 | 37.00 | 30.49 | 2.49× |
| `crop.small` | 64 | 2,048 | 3 | 10.78 | 13.64 | 477.07 | 1478.83 | 193.09 | 1.27× |
| `crop.offsets.small` | 64 | 2,048 | 3 | 14.04 | 19.99 | 632.78 | 1618.29 | 188.16 | 1.42× |
| `line.bbox.rotated` | 64 | 2,048 | 20 | 0.6483 | 0.6786 | 1.73 | 0.2332 | — | 1.05× |
| `segment.bbox.rotated` | 64 | 2,048 | 480 | 4.81 | 6.07 | 4.91 | 3.79 | 5.68 | 1.26× |
| `segment.intersects.rotated` | 64 | 2,048 | 185 | 9.53 | 64.30 | 59.08 | 619.53 | 64.72 | 6.75× |
| `line.intersects.rotated` | 64 | 2,048 | 6 | 3.47 | 22.22 | 160.48 | 1856.25 | 120.59 | 6.39× |
| `crop.rotated` | 64 | 2,048 | 6 | 36.42 | 60.93 | 274.96 | 4791.38 | 622.77 | 1.67× |
| `crop.offsets.rotated` | 64 | 2,048 | 6 | 43.95 | 76.21 | 591.30 | 4990.58 | 612.84 | 1.73× |
| `line.bbox.concave` | 64 | 2,048 | 24 | 0.7161 | 0.7757 | 1.79 | 0.2553 | — | 1.08× |
| `segment.bbox.concave` | 64 | 2,048 | 2,363 | 10.01 | 16.68 | 18.25 | 11.41 | 25.88 | 1.67× |
| `segment.intersects.concave` | 64 | 2,048 | 2,036 | 46.74 | 322.16 | 152.13 | 1006.46 | 648.03 | 6.89× |
| `line.intersects.concave` | 64 | 2,048 | 22 | 2.64 | 13.32 | 192.88 | 457.02 | 1305.12 | 5.05× |
| `crop.concave` | 64 | 2,048 | 30 | 76.37 | 105.00 | 646.78 | 11080.46 | 1599.42 | 1.37× |
| `crop.offsets.concave` | 64 | 2,048 | 30 | 108.91 | 172.26 | 2260.75 | 13195.04 | 1539.17 | 1.58× |
| `line.bbox.large` | 64 | 2,048 | 42 | 0.8682 | 0.9644 | 2.03 | 0.3424 | — | 1.11× |
| `segment.bbox.large` | 64 | 2,048 | 23,383 | 56.10 | 124.90 | 147.57 | 87.93 | 255.25 | 2.23× |
| `segment.intersects.large` | 64 | 2,048 | 23,383 | 56.19 | 153.95 | 1511.33 | 834.78 | 8766.04 | 2.74× |
| `line.intersects.large` | 64 | 2,048 | 42 | 2.43 | 7.66 | 305.00 | 31.84 | 15714.17 | 3.15× |
| `crop.large` | 64 | 2,048 | 67 | 391.30 | 489.93 | 1737.50 | 21460.29 | 3346.00 | 1.25× |
| `crop.offsets.large` | 64 | 2,048 | 67 | 461.22 | 665.20 | 5481.50 | 25920.54 | 3191.96 | 1.44× |
| `line.intersects.64` | 64 | 2,048 | 158 | 98.55 | 262.90 | 31470.67 | 2505.58 | 1639.83 | 2.67× |
| `segment.bbox.small.48` | 64 | 2,048 | 1,794 | 53.92 | 63.41 | 106.24 | 34.40 | 57.53 | 1.18× |
| `segment.intersects.small.48` | 64 | 2,048 | 1,793 | 57.35 | 71.09 | 241.73 | 105.43 | 691.97 | 1.24× |
| `segment.bbox.rotated.48` | 64 | 2,048 | 22,984 | 259.64 | 342.84 | 277.86 | 189.10 | 314.24 | 1.32× |
| `segment.intersects.rotated.48` | 64 | 2,048 | 9,241 | 554.83 | 3342.29 | 3155.17 | 30364.96 | 4303.67 | 6.02× |
| `project.1` | 64 | 2,048 | 1 | 8.55 | 20.27 | 195.41 | 32.21 | 35.20 | 2.37× |
| `project.5` | 64 | 2,048 | 5 | 14.06 | 33.41 | 461.34 | 85.02 | 36.33 | 2.38× |
| `project.all` | 64 | 2,048 | 15 | 19.46 | 46.53 | 805.72 | 264.48 | 37.22 | 2.39× |
| `return.1` | 64 | 2,048 | 1 | 14.45 | 40.62 | 448.85 | 73.91 | 375.73 | 2.81× |
| `return.5` | 64 | 2,048 | 5 | 25.90 | 57.66 | 807.69 | 132.71 | 352.30 | 2.23× |
| `return.all` | 64 | 2,048 | 64 | 51.54 | 106.62 | 3180.46 | 921.96 | 350.65 | 2.07× |

<!-- benchmark:end -->
