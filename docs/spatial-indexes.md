# Rectangle and Geobuf indexes

[Run or refresh the benchmarks](benchmarks.md) · [Measurement environment](benchmarks.md#measurement-environment) · [Reference projects](dependencies.md#algorithm-and-api-references)

Use `Flatbush` when the rectangles are known up front. Use `RBush` to insert and remove Python objects. Both return candidates whose **bounds** meet the query, including contact at an edge or corner. For geometry predicates see [STRtree](line-performance.md).

```python
import numpy as np
from notshapely.extras import Flatbush

bounds = np.array([[0, 0, 1, 1], [3, 4, 5, 6]], dtype=np.float64)
tree = Flatbush.load(bounds)
windows = np.array([[1, 1], [2, 2], [4, 5]], dtype=np.float64)
ids, offsets = tree.search_batch(windows)
assert offsets.tolist() == [0, 1, 1, 2]
for i, window in enumerate(windows):
    assert ids[offsets[i]:offsets[i + 1]].tolist() == tree.search(window)
```

Each row is either a point `[x, y]` or a box `[xmin, ymin, xmax, ymax]`. The two NumPy arrays use `intp`. Empty result rows repeat an offset. The arrays remain valid after the tree is released. Batch queries preserve the scalar traversal order. The order can change when rebuilding the index. Equal distances in `neighbors` use insertion order.

`search_batch` copies the query bounds before releasing the Python GIL for traversal. Multiple threads can query the same finished Flatbush. Each call owns its result buffers.

## Packing and traversal

The [Flatbush 4.8 announcement](https://x.com/mourner/status/2125344444601794952) and [4.10 release notes](https://github.com/mourner/flatbush/releases/tag/v4.10.0) describe the upstream indexing work. The [shared packed R-tree](../src/notshapely/include/packedrtree.hpp) computes each center's Hilbert key once, sorts compact pairs of keys and row numbers, then gathers the original rectangles in that order. A tree with one leaf group needs no sorting. For larger trees, comparison sorting gives way to stable radix sorting at 128 rows. From 2,048 rows onward, three passes cover the 32-bit keys. [Flatbush and RBush](../src/notshapely/include/extras/spatial.hpp) and [GeobufIndex](../src/notshapely/include/geobuf/index.hpp) use the same tree. The [segment index](line-performance.md#repeated-queries) also uses the same Hilbert sort.

A query that covers an entire subtree can take its contiguous range of leaves. When the node capacity is at least 12, the search checks four sibling boxes at a time and visits matches in leaf order. Smaller nodes use a scalar loop. A collision query stops at the first accepted match.

For up to 16 neighbors on trees with fanout at most 32, an unfiltered query visits the closest child first and tightens its distance limit as it finds hits. Equidistant candidates stay eligible. Filtered nearest queries use a priority queue so callbacks still see candidates in distance order.

## Binary exchange

`Flatbush.from_bytes` accepts the [Flatbush v3](https://github.com/mourner/flatbush/tree/v4.10.0) Float64 layout. It validates the leaf coordinates and insertion IDs, retains leaf order and calculates fresh parent bounds. [Interoperability tests](../tests/test_spatial_indexes.py) cover Hilbert and STR packing, both index widths and a byte offset. For a single item geoindex-rs 0.2.1 writes a 42-byte tree without a parent. notshapely reads that form and writes the 76-byte JavaScript form with a root. Use at least two items for exchange in both directions with this version of geoindex-rs.

## Geobuf indexes

The Geobuf `.idx` file stores a tree with the root first. Each node has four double-precision coordinates and a 64-bit offset. A parent points to its first child. A leaf points to the original feature number. New builds order the leaves by Hilbert key without moving any features in the `.pbf` file. A query returns a set of candidate feature numbers. Multiple leaves for the same feature contribute one number, including in older per-segment indexes.

The reader keeps the stored leaf order, checks child links and feature numbers, and reconstructs parent bounds. File and memory indexes use the same bytes. [Tests](../tests/test_geobuf_index.py) read a pair of files written by 0.4.1. You can keep using an existing index with its matching data. Rebuild only the index to give previously unordered leaves the new spatial ordering. Rebuild it whenever the data changes.

## Workloads

Run `make benchmark_spatial` for the comparison alone. [compare_spatial.py](../benchmarks/compare_spatial.py) generates the same Float64 rectangles for each library. Lower corners are uniform on the unit square. Each side length is independently uniform from 0 to 0.003. Searches and distances are checked against NumPy outside the timer.

- `flat.build` includes construction from NumPy arrays. geoindex-rs uses its packed R-tree builder. rstar-python builds a mutable 2D box tree from separate lower and upper corners.
- `search` times one square window. Its suffix is the side length. `batch` times one call with 32 or 1,024 small windows or eight large windows, including the ID and offset arrays. The two numbers in each batch label give the window count and side length. Builds without `search_batch` use a Python loop over scalar searches and assemble both arrays.
- `nearest` measures one query for the requested number of neighbors. Scalar searches and nearest queries keep each library's native results. Flatbush and rstar-python return Python lists, while geoindex-rs returns Arrow arrays. Converting an Arrow result into Python integers incurs additional cost outside these timings.
- `outlier` moves the final rectangle by 100 million units along both axes. Almost all centers then share one global Hilbert key. Flatbush refines large ties using local bounds. All comparisons still use the original double precision coordinates.
- `to_bytes` exports a packed tree. `from_bytes` includes validation and reconstruction. geoindex-rs can query compatible buffers directly.
- `mutable` uses prebuilt Python lists for loading. RBush retains the original objects and returns them on search. rstar-python returns row IDs.
- `geobuf.build` includes decoding a pre-encoded Geobuf collection of randomly ordered points, packing its bounds and writing the in-memory index. `geobuf.open` loads the index without the source data. Each build reads its own output. The `geobuf.query` suffix gives the window side length as a fraction of the coordinate range. The first two cases average 32 windows. The final case returns every feature. Timings include building the Python set.

## Measurements

<!-- benchmark:begin -->

Time (µs) · [All 42 cases](spatial-indexes.csv)

| Operation | Size | notshapely | Baseline | geoindex-rs | rstar-python | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `flat.build` | 1,024 | 25.34 | 406.73 | 27.54 | 103.79 | 16.05× |
| `flat.search.0.01` | 1,024 | 0.1335 | 0.1888 | 1.42 | 0.2199 | 1.41× |
| `flat.search.0.5` | 1,024 | 1.71 | 2.05 | 1.91 | 2.38 | 1.20× |
| `flat.batch.32.0.01` | 1,024 | 2.40 | 16.20 | — | 1.58 | 6.76× |
| `flat.batch.1024.0.01` | 1,024 | 49.65 | 502.24 | — | 37.94 | 10.12× |
| `flat.batch.8.0.5` | 1,024 | 4.15 | 38.21 | — | 4.51 | 9.20× |
| `flat.nearest.1` | 1,024 | 0.3573 | 0.7173 | 1.81 | — | 2.01× |
| `flat.nearest.5` | 1,024 | 0.5414 | 1.05 | 1.89 | — | 1.95× |
| `flat.nearest.50` | 1,024 | 2.53 | 3.01 | 3.10 | — | 1.19× |
| `flat.to_bytes` | 1,024 | 2.34 | 27.25 | 0.6439 | — | 11.64× |
| `flat.from_bytes` | 1,024 | 6.91 | 216.77 | — | — | 31.39× |
| `mutable.load` | 1,024 | 120.35 | 376.67 | — | 238.95 | 3.13× |
| `mutable.search.0.01` | 1,024 | 0.1041 | 0.1522 | — | 0.2118 | 1.46× |
| `outlier.build` | 1,024 | 51.51 | 247.70 | 26.13 | 104.80 | 4.81× |
| `outlier.search.0.01` | 1,024 | 0.1388 | 5.04 | 2.13 | 0.2149 | 36.31× |
| `outlier.nearest.5` | 1,024 | 0.7039 | 17.26 | 10.41 | — | 24.52× |
| `geobuf.build` | 1,024 | 649.75 | 644.58 | — | — | 0.99× |
| `geobuf.open` | 1,024 | 7.64 | 11.00 | — | — | 1.44× |
| `geobuf.query.0.01` | 1,024 | 0.1061 | 2.03 | — | — | 19.18× |
| `geobuf.query.0.1` | 1,024 | 0.3311 | 3.04 | — | — | 9.19× |
| `geobuf.query.1.0` | 1,024 | 13.37 | 54.25 | — | — | 4.06× |
| `flat.build` | 100,000 | 2540.92 | 67581.67 | 6628.38 | 17363.33 | 26.60× |
| `flat.search.0.01` | 100,000 | 0.4733 | 0.6476 | 1.39 | 0.5527 | 1.37× |
| `flat.search.0.5` | 100,000 | 121.82 | 150.80 | 26.64 | 190.33 | 1.24× |
| `flat.batch.32.0.01` | 100,000 | 6.30 | 35.12 | — | 5.20 | 5.57× |
| `flat.batch.1024.0.01` | 100,000 | 277.81 | 1703.42 | — | 260.02 | 6.13× |
| `flat.batch.8.0.5` | 100,000 | 128.90 | 3176.12 | — | 306.23 | 24.64× |
| `flat.nearest.1` | 100,000 | 0.7114 | 1.03 | 2.02 | — | 1.45× |
| `flat.nearest.5` | 100,000 | 1.06 | 1.45 | 2.26 | — | 1.37× |
| `flat.nearest.50` | 100,000 | 3.36 | 3.76 | 3.72 | — | 1.12× |
| `flat.to_bytes` | 100,000 | 237.18 | 2648.71 | 64.87 | — | 11.17× |
| `flat.from_bytes` | 100,000 | 773.46 | 39435.54 | — | — | 50.99× |
| `mutable.load` | 100,000 | 16351.29 | 57050.58 | — | 32376.29 | 3.49× |
| `mutable.search.0.01` | 100,000 | 0.4770 | 1.37 | — | 0.5369 | 2.86× |
| `outlier.build` | 100,000 | 4684.75 | 21272.42 | 3496.58 | 16626.50 | 4.54× |
| `outlier.search.0.01` | 100,000 | 0.4684 | 527.75 | 95.91 | 0.5505 | 1126.70× |
| `outlier.nearest.5` | 100,000 | 1.31 | 2586.46 | 1718.67 | — | 1981.51× |
| `geobuf.build` | 100,000 | 71064.96 | 63684.88 | — | — | 0.90× |
| `geobuf.open` | 100,000 | 801.90 | 1190.08 | — | — | 1.48× |
| `geobuf.query.0.01` | 100,000 | 0.3762 | 212.57 | — | — | 565.05× |
| `geobuf.query.0.1` | 100,000 | 33.30 | 363.96 | — | — | 10.93× |
| `geobuf.query.1.0` | 100,000 | 1762.42 | 9123.50 | — | — | 5.18× |

<!-- benchmark:end -->
