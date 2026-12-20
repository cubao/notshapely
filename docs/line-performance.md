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

## What the script measures

[compare_fast_crossing.py](../benchmarks/compare_fast_crossing.py) generates XY roads from a fixed seed. X increases along each road so endpoint projections identify intervals unambiguously. Windows include small and large squares, a rotated rectangle and a concave polygon. The return-trip case passes the same query twice on each road, with the nearer pass on the way back.

- `line.build` includes constructing roads from coordinates and indexing them. `line.construct` and `line.index` isolate the two steps where supported. `segment.build` indexes individual segments. In build rows, hits count the items supplied.
- `bbox` counts candidate boxes. `intersects` counts exact matches. fast-crossing builds a segment index with `add_polyline` and `finish`. Converting segment labels to unique road IDs includes Python work. The other libraries build separate indexes over whole roads and individual segments.
- `first` and `second` use fresh indexes for each round. Construction and earlier calls are outside the timer. The second call can include lazy indexing of segment bounds. Other queries reuse prepared inputs. `line.intersects.64` reports total time and hits across a sequence of different windows.
- `crop` includes exact filtering and clipping. Hits count output intervals. `crop.offsets` also returns positions along the original road. fast-crossing uses `crop_labels`. Other libraries project the clipped endpoints back onto the input. This approach assumes a simple line. For repeated visits to one location see the [PolylineSlice and PolylineField examples](../tests/test_fast_crossing.py).
- `project` and `return` compute the nearest position, offset and distance on the requested roads within radius 64. The suffix indicates the result limit. `all` requests every road in range.

Outside the timer, NumPy checks segment boxes and a Shapely scan checks matching IDs, part counts, coordinates, distances and offsets. [Differential tests](../tests/test_line_windows.py) cover tangencies, repeated vertices, holes and tied projections.

## Measurements

Times are per operation. Dashes indicate unmeasured combinations.

<!-- benchmark:begin -->

Time (µs) · [All 71 cases](line-performance.csv)

| Operation | Lines | Segments per line | Hits | notshapely | Shapely | gometry | fast-crossing |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `line.build` | 256 | 256 | 256 | 383.92 | 157.80 | 354.48 | 3266.75 |
| `line.construct` | 256 | 256 | 256 | 260.28 | 152.83 | 310.72 | — |
| `line.index` | 256 | 256 | 256 | 88.05 | 4.54 | 6.41 | — |
| `segment.build` | 256 | 256 | 65,536 | 16903.88 | 11297.62 | 5970.67 | — |
| `line.bbox.small` | 256 | 256 | 69 | 0.8957 | 2.09 | 0.4086 | — |
| `line.intersects.first` | 256 | 256 | 5 | 17.54 | 236.88 | 21.12 | 13.79 |
| `line.intersects.second` | 256 | 256 | 5 | 15.92 | 230.33 | 20.67 | 11.04 |
| `segment.bbox.small` | 256 | 256 | 16 | 0.6700 | 1.59 | 0.2748 | 0.7442 |
| `segment.intersects.small` | 256 | 256 | 15 | 0.8958 | 3.57 | 0.9362 | 5.85 |
| `line.intersects.small` | 256 | 256 | 5 | 3.56 | 231.25 | 20.71 | 10.10 |
| `crop.small` | 256 | 256 | 5 | 13.45 | 262.96 | 268.36 | 49.14 |
| `crop.offsets.small` | 256 | 256 | 5 | 18.22 | 302.27 | 307.39 | 46.54 |
| `line.bbox.rotated` | 256 | 256 | 81 | 0.9441 | 2.10 | 0.4509 | — |
| `segment.bbox.rotated` | 256 | 256 | 223 | 2.69 | 3.13 | 1.48 | 2.83 |
| `segment.intersects.rotated` | 256 | 256 | 90 | 25.36 | 33.87 | 254.04 | 30.58 |
| `line.intersects.rotated` | 256 | 256 | 19 | 13.81 | 107.68 | 983.53 | 55.59 |
| `crop.rotated` | 256 | 256 | 21 | 49.95 | 234.72 | 1944.21 | 305.44 |
| `crop.offsets.rotated` | 256 | 256 | 21 | 67.71 | 374.91 | 2095.67 | 291.83 |
| `line.bbox.concave` | 256 | 256 | 94 | 0.9824 | 2.18 | 0.4909 | — |
| `segment.bbox.concave` | 256 | 256 | 1,161 | 6.47 | 8.96 | 3.46 | 11.95 |
| `segment.intersects.concave` | 256 | 256 | 1,065 | 133.33 | 90.11 | 334.54 | 300.85 |
| `line.intersects.concave` | 256 | 256 | 79 | 14.04 | 136.82 | 332.14 | 582.94 |
| `crop.concave` | 256 | 256 | 98 | 149.75 | 802.28 | 4447.67 | 702.35 |
| `crop.offsets.concave` | 256 | 256 | 98 | 233.21 | 1426.94 | 5101.17 | 653.84 |
| `line.bbox.large` | 256 | 256 | 173 | 1.34 | 2.61 | 0.7652 | — |
| `segment.bbox.large` | 256 | 256 | 12,083 | 50.12 | 68.31 | 29.38 | 116.67 |
| `segment.intersects.large` | 256 | 256 | 12,082 | 73.09 | 681.50 | 427.10 | 3495.88 |
| `line.intersects.large` | 256 | 256 | 173 | 8.51 | 177.63 | 23.75 | 6622.62 |
| `crop.large` | 256 | 256 | 276 | 490.46 | 2150.96 | 9720.92 | 1854.58 |
| `crop.offsets.large` | 256 | 256 | 276 | 748.71 | 3902.58 | 11354.33 | 1652.17 |
| `line.intersects.64` | 256 | 256 | 629 | 275.01 | 14211.21 | 1291.50 | 1084.44 |
| `project.1` | 256 | 256 | 1 | 16.83 | 85.37 | 29.54 | 20.32 |
| `project.5` | 256 | 256 | 5 | 22.60 | 173.04 | 40.22 | 21.47 |
| `project.all` | 256 | 256 | 65 | 47.04 | 417.62 | 215.83 | 30.11 |
| `line.build` | 64 | 2,048 | 64 | 656.02 | 243.54 | 682.39 | 5316.29 |
| `line.construct` | 64 | 2,048 | 64 | 486.00 | 241.88 | 605.81 | — |
| `line.index` | 64 | 2,048 | 64 | 102.27 | 1.52 | 1.32 | — |
| `segment.build` | 64 | 2,048 | 131,072 | 35123.33 | 24431.04 | 12855.67 | — |
| `line.bbox.small` | 64 | 2,048 | 17 | 0.5548 | 1.55 | 0.1988 | — |
| `line.intersects.first` | 64 | 2,048 | 3 | 27.25 | 384.08 | 32.00 | 33.33 |
| `line.intersects.second` | 64 | 2,048 | 3 | 60.58 | 381.04 | 31.71 | 27.79 |
| `segment.bbox.small` | 64 | 2,048 | 48 | 0.9309 | 1.94 | 0.5588 | 1.04 |
| `segment.intersects.small` | 64 | 2,048 | 48 | 1.12 | 4.79 | 2.09 | 13.84 |
| `line.intersects.small` | 64 | 2,048 | 3 | 2.53 | 383.14 | 31.78 | 26.80 |
| `crop.small` | 64 | 2,048 | 3 | 11.34 | 421.78 | 1213.90 | 177.44 |
| `crop.offsets.small` | 64 | 2,048 | 3 | 16.99 | 566.77 | 1352.71 | 169.68 |
| `line.bbox.rotated` | 64 | 2,048 | 20 | 0.5829 | 1.56 | 0.1959 | — |
| `segment.bbox.rotated` | 64 | 2,048 | 480 | 4.91 | 4.39 | 3.17 | 5.16 |
| `segment.intersects.rotated` | 64 | 2,048 | 185 | 52.73 | 52.03 | 522.04 | 58.19 |
| `line.intersects.rotated` | 64 | 2,048 | 6 | 17.99 | 139.90 | 1569.33 | 107.57 |
| `crop.rotated` | 64 | 2,048 | 6 | 50.01 | 233.61 | 3943.67 | 561.22 |
| `crop.offsets.rotated` | 64 | 2,048 | 6 | 60.46 | 511.62 | 4233.25 | 559.48 |
| `line.bbox.concave` | 64 | 2,048 | 24 | 0.6240 | 1.60 | 0.2047 | — |
| `segment.bbox.concave` | 64 | 2,048 | 2,363 | 13.05 | 16.12 | 9.94 | 23.34 |
| `segment.intersects.concave` | 64 | 2,048 | 2,036 | 261.93 | 133.52 | 874.00 | 563.49 |
| `line.intersects.concave` | 64 | 2,048 | 22 | 10.90 | 166.27 | 374.48 | 1084.21 |
| `crop.concave` | 64 | 2,048 | 30 | 83.44 | 552.87 | 9290.25 | 1383.33 |
| `crop.offsets.concave` | 64 | 2,048 | 30 | 134.09 | 1900.88 | 10657.42 | 1329.48 |
| `line.bbox.large` | 64 | 2,048 | 42 | 0.7645 | 1.74 | 0.3156 | — |
| `segment.bbox.large` | 64 | 2,048 | 23,383 | 95.47 | 134.98 | 73.57 | 225.39 |
| `segment.intersects.large` | 64 | 2,048 | 23,383 | 121.59 | 1308.25 | 734.09 | 7216.38 |
| `line.intersects.large` | 64 | 2,048 | 42 | 6.22 | 270.39 | 27.58 | 13090.67 |
| `crop.large` | 64 | 2,048 | 67 | 367.72 | 1512.50 | 18224.79 | 2902.58 |
| `crop.offsets.large` | 64 | 2,048 | 67 | 496.06 | 4526.04 | 21465.96 | 2729.71 |
| `line.intersects.64` | 64 | 2,048 | 158 | 195.21 | 26493.17 | 2133.62 | 1336.92 |
| `project.1` | 64 | 2,048 | 1 | 16.35 | 167.46 | 30.16 | 31.62 |
| `project.5` | 64 | 2,048 | 5 | 23.18 | 393.02 | 81.52 | 32.19 |
| `project.all` | 64 | 2,048 | 15 | 32.75 | 692.42 | 240.80 | 33.23 |
| `return.1` | 64 | 2,048 | 1 | 35.75 | 400.14 | 64.74 | 324.40 |
| `return.5` | 64 | 2,048 | 5 | 49.66 | 707.94 | 110.39 | 320.87 |
| `return.all` | 64 | 2,048 | 64 | 94.41 | 2730.79 | 813.68 | 328.57 |

<!-- benchmark:end -->
