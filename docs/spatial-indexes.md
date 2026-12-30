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

On macOS or Linux, run `.venv/bin/python benchmarks/geobuf_memory.py` to measure file and in-memory builds in fresh Python processes. The benchmark writes 100,000 XYZ LineString features with nested properties in a separate process. It reports the median of five builds and the increase in peak resident memory after loading the input. It also compares the two indexes byte for byte.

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
| `flat.build` | 1,024 | 22.66 | 22.59 | 25.08 | 89.83 | 1.00× |
| `flat.search.0.01` | 1,024 | 0.1177 | 0.1168 | 1.23 | 0.1846 | 0.99× |
| `flat.search.0.5` | 1,024 | 1.44 | 1.44 | 1.64 | 2.11 | 1.00× |
| `flat.batch.32.0.01` | 1,024 | 2.10 | 2.13 | — | 1.43 | 1.02× |
| `flat.batch.1024.0.01` | 1,024 | 42.18 | 43.06 | — | 33.64 | 1.02× |
| `flat.batch.8.0.5` | 1,024 | 3.61 | 3.62 | — | 4.01 | 1.00× |
| `flat.nearest.1` | 1,024 | 0.3097 | 0.3189 | 1.51 | — | 1.03× |
| `flat.nearest.5` | 1,024 | 0.4647 | 0.4768 | 1.65 | — | 1.03× |
| `flat.nearest.50` | 1,024 | 2.19 | 2.23 | 2.74 | — | 1.01× |
| `flat.to_bytes` | 1,024 | 2.13 | 2.16 | 0.4950 | — | 1.01× |
| `flat.from_bytes` | 1,024 | 6.23 | 5.98 | — | — | 0.96× |
| `mutable.load` | 1,024 | 105.81 | 108.51 | — | 207.87 | 1.03× |
| `mutable.search.0.01` | 1,024 | 0.0920 | 0.0926 | — | 0.1836 | 1.01× |
| `outlier.build` | 1,024 | 44.56 | 44.92 | 23.14 | 86.18 | 1.01× |
| `outlier.search.0.01` | 1,024 | 0.1167 | 0.1207 | 1.79 | 0.1849 | 1.03× |
| `outlier.nearest.5` | 1,024 | 0.6066 | 0.6074 | 8.31 | — | 1.00× |
| `geobuf.build` | 1,024 | 536.58 | 545.33 | — | — | 1.02× |
| `geobuf.open` | 1,024 | 6.37 | 6.55 | — | — | 1.03× |
| `geobuf.query.0.01` | 1,024 | 0.0906 | 0.0908 | — | — | 1.00× |
| `geobuf.query.0.1` | 1,024 | 0.2750 | 0.2775 | — | — | 1.01× |
| `geobuf.query.1.0` | 1,024 | 11.61 | 11.85 | — | — | 1.02× |
| `flat.build` | 100,000 | 2150.29 | 2273.12 | 5549.88 | 13917.04 | 1.06× |
| `flat.search.0.01` | 100,000 | 0.4141 | 0.4179 | 1.21 | 0.4724 | 1.01× |
| `flat.search.0.5` | 100,000 | 106.04 | 106.18 | 22.87 | 148.40 | 1.00× |
| `flat.batch.32.0.01` | 100,000 | 5.60 | 5.62 | — | 4.39 | 1.00× |
| `flat.batch.1024.0.01` | 100,000 | 173.44 | 167.91 | — | 261.52 | 0.97× |
| `flat.batch.8.0.5` | 100,000 | 99.10 | 99.50 | — | 242.35 | 1.00× |
| `flat.nearest.1` | 100,000 | 0.6334 | 0.6301 | 1.80 | — | 0.99× |
| `flat.nearest.5` | 100,000 | 0.8984 | 0.8861 | 1.98 | — | 0.99× |
| `flat.nearest.50` | 100,000 | 2.92 | 2.88 | 3.22 | — | 0.99× |
| `flat.to_bytes` | 100,000 | 202.71 | 203.26 | 53.82 | — | 1.00× |
| `flat.from_bytes` | 100,000 | 616.94 | 650.58 | — | — | 1.05× |
| `mutable.load` | 100,000 | 11846.12 | 12657.75 | — | 26247.04 | 1.07× |
| `mutable.search.0.01` | 100,000 | 0.4213 | 0.4297 | — | 0.4828 | 1.02× |
| `outlier.build` | 100,000 | 4189.46 | 4073.83 | 3047.12 | 13755.58 | 0.97× |
| `outlier.search.0.01` | 100,000 | 0.4196 | 0.4167 | 76.36 | 0.4848 | 0.99× |
| `outlier.nearest.5` | 100,000 | 1.23 | 1.25 | 1294.95 | — | 1.02× |
| `geobuf.build` | 100,000 | 54849.58 | 54813.46 | — | — | 1.00× |
| `geobuf.open` | 100,000 | 595.79 | 620.75 | — | — | 1.04× |
| `geobuf.query.0.01` | 100,000 | 0.3296 | 0.3301 | — | — | 1.00× |
| `geobuf.query.0.1` | 100,000 | 25.66 | 27.56 | — | — | 1.07× |
| `geobuf.query.1.0` | 100,000 | 1328.69 | 1342.12 | — | — | 1.01× |

<!-- benchmark:end -->
