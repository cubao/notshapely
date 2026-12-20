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
| `flat.build` | 1,024 | 22.77 | 22.64 | 24.96 | 88.12 | 0.99× |
| `flat.search.0.01` | 1,024 | 0.1145 | 0.1157 | 1.17 | 0.1876 | 1.01× |
| `flat.search.0.5` | 1,024 | 1.47 | 1.44 | 1.65 | 2.19 | 0.97× |
| `flat.batch.32.0.01` | 1,024 | 2.13 | 2.08 | — | 1.46 | 0.97× |
| `flat.batch.1024.0.01` | 1,024 | 42.64 | 43.25 | — | 33.34 | 1.01× |
| `flat.batch.8.0.5` | 1,024 | 3.60 | 3.67 | — | 4.04 | 1.02× |
| `flat.nearest.1` | 1,024 | 0.3096 | 0.3151 | 1.49 | — | 1.02× |
| `flat.nearest.5` | 1,024 | 0.4737 | 0.4791 | 1.65 | — | 1.01× |
| `flat.nearest.50` | 1,024 | 2.27 | 2.24 | 2.75 | — | 0.99× |
| `flat.to_bytes` | 1,024 | 2.12 | 2.18 | 0.5080 | — | 1.03× |
| `flat.from_bytes` | 1,024 | 6.21 | 5.93 | — | — | 0.96× |
| `mutable.load` | 1,024 | 106.93 | 108.88 | — | 211.64 | 1.02× |
| `mutable.search.0.01` | 1,024 | 0.0927 | 0.0922 | — | 0.1840 | 0.99× |
| `outlier.build` | 1,024 | 44.66 | 44.85 | 22.97 | 88.46 | 1.00× |
| `outlier.search.0.01` | 1,024 | 0.1188 | 0.1190 | 1.84 | 0.1853 | 1.00× |
| `outlier.nearest.5` | 1,024 | 0.6170 | 0.6075 | 8.48 | — | 0.98× |
| `geobuf.build` | 1,024 | 549.49 | 543.65 | — | — | 0.99× |
| `geobuf.open` | 1,024 | 7.38 | 6.67 | — | — | 0.90× |
| `geobuf.query.0.01` | 1,024 | 0.0918 | 0.0914 | — | — | 1.00× |
| `geobuf.query.0.1` | 1,024 | 0.2904 | 0.2773 | — | — | 0.95× |
| `geobuf.query.1.0` | 1,024 | 12.14 | 11.82 | — | — | 0.97× |
| `flat.build` | 100,000 | 2135.46 | 2153.58 | 5613.04 | 14343.92 | 1.01× |
| `flat.search.0.01` | 100,000 | 0.4136 | 0.4162 | 1.30 | 0.4835 | 1.01× |
| `flat.search.0.5` | 100,000 | 110.25 | 108.87 | 24.27 | 154.47 | 0.99× |
| `flat.batch.32.0.01` | 100,000 | 5.78 | 5.60 | — | 4.66 | 0.97× |
| `flat.batch.1024.0.01` | 100,000 | 171.10 | 171.58 | — | 181.08 | 1.00× |
| `flat.batch.8.0.5` | 100,000 | 101.04 | 99.37 | — | 242.20 | 0.98× |
| `flat.nearest.1` | 100,000 | 0.6391 | 0.6383 | 1.79 | — | 1.00× |
| `flat.nearest.5` | 100,000 | 0.8944 | 0.8936 | 1.98 | — | 1.00× |
| `flat.nearest.50` | 100,000 | 3.02 | 2.94 | 3.27 | — | 0.97× |
| `flat.to_bytes` | 100,000 | 203.93 | 203.07 | 57.98 | — | 1.00× |
| `flat.from_bytes` | 100,000 | 651.42 | 640.50 | — | — | 0.98× |
| `mutable.load` | 100,000 | 12336.17 | 12105.79 | — | 26022.62 | 0.98× |
| `mutable.search.0.01` | 100,000 | 0.4248 | 0.4286 | — | 0.4866 | 1.01× |
| `outlier.build` | 100,000 | 4089.83 | 4063.88 | 3004.54 | 13987.58 | 0.99× |
| `outlier.search.0.01` | 100,000 | 0.4214 | 0.4155 | 84.03 | 0.5167 | 0.99× |
| `outlier.nearest.5` | 100,000 | 1.25 | 1.26 | 1312.06 | — | 1.01× |
| `geobuf.build` | 100,000 | 54508.58 | 55782.92 | — | — | 1.02× |
| `geobuf.open` | 100,000 | 676.42 | 649.71 | — | — | 0.96× |
| `geobuf.query.0.01` | 100,000 | 0.3445 | 0.3336 | — | — | 0.97× |
| `geobuf.query.0.1` | 100,000 | 25.22 | 25.14 | — | — | 1.00× |
| `geobuf.query.1.0` | 100,000 | 1415.27 | 1359.62 | — | — | 0.96× |

<!-- benchmark:end -->
