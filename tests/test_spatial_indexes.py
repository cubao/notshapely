"""Check batched queries and optional spatial indexes against NumPy."""

import sys

import numpy as np
import pytest

from notshapely.extras import Flatbush, RBush


def boxes(n):
    rng = np.random.default_rng(17)
    lo = rng.uniform(-10, 10, (n, 2))
    return np.column_stack((lo, lo + rng.random((n, 2))))


@pytest.mark.skipif(
    sys.platform == "emscripten" and not sys._emscripten_info.pthreads,
    reason="This WebAssembly build has no threads",
)
def test_concurrent_batches_share_only_the_finished_tree():
    from concurrent.futures import ThreadPoolExecutor

    tree = Flatbush.load(boxes(8192))
    windows = boxes(512).reshape(8, 64, 4)
    expected = [[tree.search(q) for q in rows] for rows in windows]
    with ThreadPoolExecutor(max_workers=4) as pool:
        results = list(pool.map(tree.search_batch, list(windows) * 2))
    del tree
    for (ids, offsets), rows in zip(results, expected * 2):
        assert len(offsets) == len(rows) + 1
        for i, row in enumerate(rows):
            assert ids[offsets[i] : offsets[i + 1]].tolist() == row
    assert not np.shares_memory(results[0][0], results[len(windows)][0])
    assert not np.shares_memory(results[0][1], results[len(windows)][1])


@pytest.mark.parametrize("method", ["hilbert", "str"])
@pytest.mark.parametrize("count,fanout", [(1, 16), (17, 4), (2049, 8), (16500, 16)])
def test_flatbush_exchange(count, fanout, method):
    rt = pytest.importorskip("geoindex_rs.rtree")
    data = boxes(count)
    builder = rt.RTreeBuilder(count, node_size=fanout)
    builder.add(data)
    encoded = bytes(builder.finish(method=method))
    restored = Flatbush.from_bytes(b"abcdefgh" + encoded, 8)
    assert restored.node_size == fanout
    if count == 1:
        # The Rust writer omits the root for a singleton. Flatbush JS
        # always writes one, and the Rust reader requires the shorter form.
        assert restored.search(data[0]) == [0]
        assert restored.neighbors(0, 0) == [0]
        assert len(restored.data) == 76
        return
    assert restored.data == encoded
    native = Flatbush.load(data, fanout)
    for p in np.random.default_rng(18).uniform(-10, 10, (12, 2)):
        q = (*p, *(p + 1))
        lo, hi = data[:, :2], data[:, 2:]
        ids = np.flatnonzero(((lo <= p + 1) & (hi >= p)).all(axis=1)).tolist()
        assert sorted(restored.search(q)) == ids
        assert sorted(rt.search(native.data, *q).to_pylist()) == ids
        d = np.maximum(np.maximum(lo - p, p - hi), 0)
        distances = np.hypot(*d.T)
        # Equal-distance rectangles may be returned in different orders.
        expected = np.argsort(distances, kind="stable")[:5]
        assert restored.neighbors(*p, 5) == expected.tolist()
        other = rt.neighbors(native.data, *p, max_results=5).to_pylist()
        np.testing.assert_array_equal(distances[other], distances[expected])


def test_rstar_bulk_insert_and_remove():
    rstar = pytest.importorskip("rstar_python")
    data = boxes(1024)
    rows = data.tolist()
    ids = {id(row): i for i, row in enumerate(rows)}
    ours = RBush().load(rows[:900])
    other = rstar.BBoxRTree(2)
    other.bulk_load(data[:900, :2], data[:900, 2:])
    for i in range(900, len(rows)):
        ours.insert(rows[i])
        other.insert(rows[i][:2], rows[i][2:], data=i)
    live = np.ones(len(data), dtype=bool)
    for i in range(0, len(data), 3):
        ours.remove(rows[i])
        assert other.remove_item(rows[i][:2], rows[i][2:], i)
        live[i] = False
    assert len(ours) == len(other) == live.sum()
    for p in np.random.default_rng(19).uniform(-10, 10, (32, 2)):
        hits = ((data[:, :2] <= p + 1) & (data[:, 2:] >= p)).all(axis=1)
        expected = np.flatnonzero(hits & live).tolist()
        assert sorted(ids[id(v)] for v in ours.search(*p, *(p + 1))) == expected
        assert sorted(other.intersection(p, p + 1)) == expected
