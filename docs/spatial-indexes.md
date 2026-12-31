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

The writer scans feature offsets and then decodes one feature at a time. A file build maps the source read-only. Memory for offsets, IDs and bounding boxes grows with the feature count, while the decoded geometry and properties are released after each row. Features without bounds have no leaf and can still be decoded. ID lookup uses the feature ID first, then the first available property among `id`, `feature_id` and `fid`. IDs are strings in the index. For duplicate IDs the first row wins.

| Operation | Inputs | State after success |
| --- | --- | --- |
| `index.init(idx)` | Index bytes | Spatial queries only |
| `index.init(idx, data)` | Index and Geobuf bytes | Queries and decoding from an owned copy |
| `index.mmap_init(idx_path, data_path)` | Index and Geobuf paths | Queries and decoding from a read-only data mapping |
| `index.mmap_init(data_path)` | Geobuf path | Attach a data mapping to the current index |

If loading fails, the previous index and data remain available. The loader checks the file length and collection header. It verifies each feature span when decoding that row. These checks cannot identify every pair of different files with the same layout. Keep the original data unchanged while it is mapped.

The reader keeps the stored leaf order, checks child links and feature numbers, and reconstructs parent bounds. File and memory indexes use the same bytes. [Tests](../tests/test_geobuf_index.py) read a pair of files written by 0.4.1. You can keep using an existing index with its matching data. Rebuild only the index to give previously unordered leaves the new spatial ordering. Rebuild it whenever the data changes.

On macOS or Linux, run `.venv/bin/python benchmarks/geobuf_memory.py` to measure file and in-memory builds in fresh Python processes. The benchmark writes 100,000 XYZ LineString features with nested properties in a separate process. It reports the median of five builds and the increase in peak resident memory after loading the input. It also compares the two indexes byte for byte. See the [0.7.0 memory and build times](history/README.md#geobuf-index-builds) for seven paired runs against 0.6.3.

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
| `flat.build` | 1,024 | 21.15 | 21.26 | 25.84 | 96.83 | 1.01× |
| `flat.search.0.01` | 1,024 | 0.1172 | 0.1206 | 1.27 | 0.1962 | 1.03× |
| `flat.search.0.5` | 1,024 | 1.49 | 1.62 | 1.74 | 2.20 | 1.08× |
| `flat.batch.32.0.01` | 1,024 | 2.16 | 2.13 | — | 1.49 | 0.99× |
| `flat.batch.1024.0.01` | 1,024 | 45.72 | 45.46 | — | 34.13 | 0.99× |
| `flat.batch.8.0.5` | 1,024 | 3.76 | 3.60 | — | 4.24 | 0.96× |
| `flat.nearest.1` | 1,024 | 0.2888 | 0.3093 | 1.67 | — | 1.07× |
| `flat.nearest.5` | 1,024 | 0.4756 | 0.4875 | 1.75 | — | 1.03× |
| `flat.nearest.50` | 1,024 | 2.12 | 2.22 | 3.01 | — | 1.05× |
| `flat.to_bytes` | 1,024 | 2.10 | 2.13 | 0.7539 | — | 1.02× |
| `flat.from_bytes` | 1,024 | 6.35 | 7.28 | — | — | 1.15× |
| `mutable.load` | 1,024 | 93.84 | 98.07 | — | 240.77 | 1.05× |
| `mutable.search.0.01` | 1,024 | 0.0950 | 0.0998 | — | 0.1984 | 1.05× |
| `outlier.build` | 1,024 | 43.22 | 45.75 | 29.67 | 92.30 | 1.06× |
| `outlier.search.0.01` | 1,024 | 0.1392 | 0.1281 | 1.99 | 0.1945 | 0.92× |
| `outlier.nearest.5` | 1,024 | 0.6134 | 0.6008 | 8.76 | — | 0.98× |
| `geobuf.build` | 1,024 | 414.23 | 469.10 | — | — | 1.13× |
| `geobuf.open` | 1,024 | 6.15 | 6.61 | — | — | 1.07× |
| `geobuf.query.0.01` | 1,024 | 0.0853 | 0.0937 | — | — | 1.10× |
| `geobuf.query.0.1` | 1,024 | 0.2791 | 0.2875 | — | — | 1.03× |
| `geobuf.query.1.0` | 1,024 | 11.05 | 11.82 | — | — | 1.07× |
| `flat.build` | 100,000 | 2052.79 | 2274.71 | 6083.58 | 15618.50 | 1.11× |
| `flat.search.0.01` | 100,000 | 0.4196 | 0.4356 | 1.40 | 0.5245 | 1.04× |
| `flat.search.0.5` | 100,000 | 109.97 | 137.76 | 29.41 | 172.64 | 1.25× |
| `flat.batch.32.0.01` | 100,000 | 5.87 | 6.08 | — | 4.77 | 1.04× |
| `flat.batch.1024.0.01` | 100,000 | 198.27 | 179.13 | — | 183.88 | 0.90× |
| `flat.batch.8.0.5` | 100,000 | 101.53 | 102.03 | — | 261.55 | 1.00× |
| `flat.nearest.1` | 100,000 | 0.6049 | 0.6777 | 1.89 | — | 1.12× |
| `flat.nearest.5` | 100,000 | 0.9287 | 0.9518 | 2.15 | — | 1.02× |
| `flat.nearest.50` | 100,000 | 2.71 | 2.74 | 3.55 | — | 1.01× |
| `flat.to_bytes` | 100,000 | 209.00 | 206.53 | 61.77 | — | 0.99× |
| `flat.from_bytes` | 100,000 | 661.71 | 688.69 | — | — | 1.04× |
| `mutable.load` | 100,000 | 12040.88 | 12835.83 | — | 30994.92 | 1.07× |
| `mutable.search.0.01` | 100,000 | 0.3949 | 0.4141 | — | 0.5035 | 1.05× |
| `outlier.build` | 100,000 | 4065.38 | 4726.38 | 3194.54 | 15847.21 | 1.16× |
| `outlier.search.0.01` | 100,000 | 0.4411 | 0.4437 | 93.59 | 0.5395 | 1.01× |
| `outlier.nearest.5` | 100,000 | 1.25 | 1.24 | 1498.27 | — | 1.00× |
| `geobuf.build` | 100,000 | 45417.67 | 53208.25 | — | — | 1.17× |
| `geobuf.open` | 100,000 | 551.45 | 611.67 | — | — | 1.11× |
| `geobuf.query.0.01` | 100,000 | 0.3508 | 0.3488 | — | — | 0.99× |
| `geobuf.query.0.1` | 100,000 | 27.89 | 28.73 | — | — | 1.03× |
| `geobuf.query.1.0` | 100,000 | 1433.00 | 1501.02 | — | — | 1.05× |

<!-- benchmark:end -->
