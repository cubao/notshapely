# Rectangle indexes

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

The [Flatbush 4.8 announcement](https://x.com/mourner/status/2125344444601794952) and [4.10 release notes](https://github.com/mourner/flatbush/releases/tag/v4.10.0) describe the upstream indexing work. The [C++ sorting code](../src/notshapely/include/hilbert_order.hpp) computes each center's Hilbert key once, sorts compact pairs of keys and row numbers, then gathers the original rectangles in that order. A single leaf needs no sorting. For larger trees, comparison sorting gives way to stable radix sorting at 128 rows. From 2,048 rows onward, three passes cover the 32-bit keys. [Flatbush and RBush](../src/notshapely/include/extras/spatial.hpp) share this packing step with the [segment index](line-performance.md#repeated-queries).

A query that covers an entire subtree can take its contiguous range of leaves. When the node capacity is at least 12, the search checks four sibling boxes at a time and visits matches in leaf order. Smaller nodes use a scalar loop. A collision query stops at the first accepted match.

For up to 16 neighbors on trees with fanout at most 32, an unfiltered query visits the closest child first and tightens its distance limit as it finds hits. Equidistant candidates stay eligible. Filtered nearest queries use a priority queue so callbacks still see candidates in distance order.

## Binary exchange

`Flatbush.from_bytes` accepts the [Flatbush v3](https://github.com/mourner/flatbush/tree/v4.10.0) Float64 layout. It validates the leaf coordinates and insertion IDs, retains leaf order and calculates fresh parent bounds. [Interoperability tests](../tests/test_spatial_indexes.py) cover Hilbert and STR packing, both index widths and a byte offset. For a single item geoindex-rs 0.2.1 writes a 42-byte tree without a parent. notshapely reads that form and writes the 76-byte JavaScript form with a root. Use at least two items for exchange in both directions with this version of geoindex-rs.

## Workloads

Run `make benchmark_spatial` for the comparison alone. [compare_spatial.py](../benchmarks/compare_spatial.py) generates the same Float64 rectangles for each library. Lower corners are uniform on the unit square. Each side length is independently uniform from 0 to 0.003. Searches and distances are checked against NumPy outside the timer.

- `flat.build` includes construction from NumPy arrays. geoindex-rs uses its packed R-tree builder. rstar-python builds a mutable 2D box tree from separate lower and upper corners.
- `search` times one square window. Its suffix is the side length. `batch` times one call with 32 or 1,024 small windows or eight large windows, including the ID and offset arrays. The two numbers in each batch label give the window count and side length. Builds without `search_batch` use a Python loop over scalar searches and assemble both arrays.
- `nearest` measures one query for the requested number of neighbors. Scalar searches and nearest queries keep each library's native results. Flatbush and rstar-python return Python lists, while geoindex-rs returns Arrow arrays. Converting an Arrow result into Python integers incurs additional cost outside these timings.
- `outlier` moves the final rectangle by 100 million units along both axes. Almost all centers then share one global Hilbert key. Flatbush refines large ties using local bounds. All comparisons still use the original double precision coordinates.
- `to_bytes` exports a packed tree. `from_bytes` includes validation and reconstruction. geoindex-rs can query compatible buffers directly.
- `mutable` uses prebuilt Python lists for loading. RBush retains the original objects and returns them on search. rstar-python returns row IDs.

## Measurements

<!-- benchmark:begin -->

Time (µs) · [All 32 cases](spatial-indexes.csv)

| Operation | Size | notshapely | Baseline | geoindex-rs | rstar-python | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `flat.build` | 1,024 | 24.75 | 363.58 | 24.86 | 89.51 | 14.69× |
| `flat.search.0.01` | 1,024 | 0.1191 | 0.1639 | 1.18 | 0.1859 | 1.38× |
| `flat.search.0.5` | 1,024 | 1.45 | 1.79 | 1.62 | 2.05 | 1.23× |
| `flat.batch.32.0.01` | 1,024 | 2.13 | 13.95 | — | 1.43 | 6.55× |
| `flat.batch.1024.0.01` | 1,024 | 43.32 | 422.56 | — | 33.21 | 9.75× |
| `flat.batch.8.0.5` | 1,024 | 3.62 | 33.24 | — | 3.94 | 9.17× |
| `flat.nearest.1` | 1,024 | 0.3020 | 0.6161 | 1.50 | — | 2.04× |
| `flat.nearest.5` | 1,024 | 0.4484 | 0.9177 | 1.67 | — | 2.05× |
| `flat.nearest.50` | 1,024 | 2.16 | 2.59 | 2.75 | — | 1.20× |
| `flat.to_bytes` | 1,024 | 2.13 | 22.95 | 0.4752 | — | 10.80× |
| `flat.from_bytes` | 1,024 | 6.92 | 184.00 | — | — | 26.60× |
| `mutable.load` | 1,024 | 108.01 | 318.81 | — | 204.52 | 2.95× |
| `mutable.search.0.01` | 1,024 | 0.0931 | 0.1279 | — | 0.1840 | 1.37× |
| `outlier.build` | 1,024 | 43.53 | 210.66 | 23.02 | 86.27 | 4.84× |
| `outlier.search.0.01` | 1,024 | 0.1210 | 4.28 | 1.78 | 0.1851 | 35.36× |
| `outlier.nearest.5` | 1,024 | 0.5783 | 13.29 | 8.27 | — | 22.98× |
| `flat.build` | 100,000 | 2283.92 | 54582.00 | 5551.50 | 13783.71 | 23.90× |
| `flat.search.0.01` | 100,000 | 0.4297 | 0.5513 | 1.25 | 0.4723 | 1.28× |
| `flat.search.0.5` | 100,000 | 109.32 | 133.43 | 23.09 | 149.73 | 1.22× |
| `flat.batch.32.0.01` | 100,000 | 5.83 | 31.24 | — | 4.45 | 5.35× |
| `flat.batch.1024.0.01` | 100,000 | 177.82 | 1193.52 | — | 258.70 | 6.71× |
| `flat.batch.8.0.5` | 100,000 | 104.58 | 2368.12 | — | 232.14 | 22.64× |
| `flat.nearest.1` | 100,000 | 0.6257 | 0.9526 | 1.78 | — | 1.52× |
| `flat.nearest.5` | 100,000 | 0.8672 | 1.31 | 1.98 | — | 1.52× |
| `flat.nearest.50` | 100,000 | 2.80 | 3.20 | 3.22 | — | 1.14× |
| `flat.to_bytes` | 100,000 | 202.44 | 2348.12 | 50.41 | — | 11.60× |
| `flat.from_bytes` | 100,000 | 668.15 | 37315.33 | — | — | 55.85× |
| `mutable.load` | 100,000 | 12053.33 | 53819.04 | — | 25997.29 | 4.47× |
| `mutable.search.0.01` | 100,000 | 0.4261 | 1.32 | — | 0.4735 | 3.09× |
| `outlier.build` | 100,000 | 4160.75 | 20653.42 | 3004.21 | 13776.00 | 4.96× |
| `outlier.search.0.01` | 100,000 | 0.4262 | 469.14 | 76.98 | 0.4842 | 1100.74× |
| `outlier.nearest.5` | 100,000 | 1.20 | 2307.24 | 1294.14 | — | 1929.77× |

<!-- benchmark:end -->
