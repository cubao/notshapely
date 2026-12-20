import json
import struct

import numpy as np
import pytest

import notshapely as ns
from notshapely.extras import Flatbush, RBush


@pytest.mark.parametrize("n", [1, 8, 217, 16500])
def test_queries(n):
    rng = np.random.default_rng(n)
    lo = rng.random((n, 2))
    hi = lo + rng.random((n, 2)) * 0.15
    boxes = np.column_stack((lo, hi))
    flat = Flatbush.load(boxes, 8)
    copy = Flatbush.from_bytes(b"12345678" + flat.data, 8)
    rows = list(map(tuple, boxes))
    ids = {id(row): i for i, row in enumerate(rows)}
    tree = RBush(8).load(rows[: n // 2])
    for row in rows[n // 2 :]:
        tree.insert(row)
    for p in rng.random((10, 2)):
        q = (*p, *(p + 0.1))
        expected = np.flatnonzero(((lo <= p + 0.1) & (hi >= p)).all(axis=1)).tolist()
        d = np.maximum(np.maximum(lo - p, p - hi), 0)
        near = np.argsort((d * d).sum(axis=1), kind="stable")[:7].tolist()
        for index in flat, copy:
            assert sorted(index.search(q)) == expected
            assert index.collides(*q) == bool(expected)
            assert index.neighbors(*p, 7) == near
        assert sorted(ids[id(row)] for row in tree.search(*q)) == expected
        assert tree.collides(q) == bool(expected)
        assert [ids[id(row)] for row in tree.neighbors(*p, 7)] == near


def test_static():
    t = Flatbush(5)
    assert t.add(1, 1) == 0
    assert t.add_all([(1, 1), (1, 1, 2, 2)]) == [1, 2]
    with pytest.raises(RuntimeError):
        t.finish()
    assert t.trim().finish() is t
    assert t.bounds == (1, 1, 2, 2)
    assert t.search((1, 1), lambda i: i == 1) == [1]
    assert t.search((1, 1), lambda i, x, y, u, v: u > 1) == [2]
    assert t.neighbors(1, 1, 2) == [0, 1]
    assert t.neighbors(1, 1, 0) == []
    assert t.neighbors(0, 0, max_distance=1) == []
    assert t.neighbors(1, 1, filter_fn=lambda i: i > 0) == [1, 2]
    for data in [b"", t.data[:-1]]:
        with pytest.raises(ValueError):
            Flatbush.from_bytes(data)


def test_dynamic():
    items = [dict(minX=i, minY=0, maxX=i + 1, maxY=1, key=i) for i in range(60)]
    t = RBush(4).load(items)
    for obj in items[:40]:
        t.remove(obj)
    assert t.neighbors(0, 0, 1)[0] is items[40]
    t.remove(items[40].copy(), lambda a, b: a["key"] == b["key"])
    assert len(t) == 19
    restored = RBush().from_json(json.dumps(t.to_json()))
    assert restored.search((41, 0)) == [items[41]]
    assert not t.clear().collides((41, 0))
    g = ns.box(0, 0, 1, 1)
    assert t.insert(g).search((1, 1))[0] is g
    with pytest.raises(ValueError):
        t.load([(0, 0), (2, 2, 1, 1)])
    assert len(t) == 1


def test_feature_duplicates():
    obj = ns.Feature(ns.box(0, 0, 1, 1))
    t = RBush().insert(obj).insert(obj)
    assert t.remove(obj).search((0, 0)) == [obj]
    assert Flatbush.load([obj]).collides(obj)
    assert t.remove(obj).all() == []


@pytest.mark.parametrize("width", [2, 4])
def test_bulk_arrays_and_iterables(width):
    data = np.arange(257 * 8, dtype=np.float64).reshape(-1, 8)[:, : 2 * width : 2]
    unaligned = np.ndarray(
        data.shape, buffer=bytearray(data.nbytes + 1), offset=1, dtype="f8"
    )
    unaligned[:] = data
    stride = 8 * width + 1
    odd = np.ndarray(
        data.shape,
        buffer=bytearray(len(data) * stride),
        strides=(stride, 8),
        dtype="f8",
    )
    odd[:] = data
    for rows in (
        data,
        data[::-1],
        np.asfortranarray(data),
        data.astype("f4"),
        data.astype("i4"),
        data.astype(">f8"),
        unaligned,
        odd,
        np.broadcast_to(data[0], data.shape),
    ):
        rows.setflags(write=False)
        expected = Flatbush.load(tuple(map(tuple, rows.tolist())), 4)
        actual = Flatbush.load(rows, 4)
        assert actual.data == expected.data
        t = Flatbush(len(rows), 4)
        assert t.add_all(iter(rows[:1])) == [0]
        assert t.add_all(rows[1:]) == list(range(1, len(rows)))
        assert t.finish().data == expected.data
        assert t.neighbors(0, 0, 5) == expected.neighbors(0, 0, 5)


@pytest.mark.filterwarnings("ignore:Warning.*converting a masked element")
def test_bulk_respects_array_subclass_semantics():
    class CustomRows(np.ndarray):
        def __iter__(self):
            yield [5.0, 6.0]

    data = np.array([[0.0, 0.0], [1.0, 1.0]])
    custom = data.view(CustomRows)
    tree = Flatbush.load(custom)
    assert len(tree) == 1 and tree.bounds == (5, 6, 5, 6)
    assert tree.search_batch(custom)[0].tolist() == [0]
    masked = np.ma.array(data, mask=[[False, False], [False, True]])
    for fn in [Flatbush.load, Flatbush(2).add_all, tree.search_batch]:
        with pytest.raises(ValueError):
            fn(masked)


def test_add_all_with_reentrant_input():
    tree = Flatbush(3)

    def boxes():
        tree.add(0, 0)
        yield (1, 1)
        yield (2, 2)

    assert tree.add_all(boxes()) == [1, 2]
    assert tree.finish().search((1, 1)) == [1]


def test_invalid_bulk_is_atomic():
    t = Flatbush(3)
    t.add(1, 2)
    for batch in (
        [[0, 0], [np.inf, 1]],
        [[0, 0], [1, np.nan]],
        [[0, 0, 1, 1], [2, 2, 1, 1]],
        [[0, 0, 0]],
        [[0, 0]] * 3,
    ):
        with pytest.raises(ValueError):
            t.add_all(np.array(batch, dtype=float))
        assert len(t) == 1
    assert t.add_all([[2, 3], [3, 4]]) == [1, 2]
    assert t.finish().bounds == (1, 2, 3, 4)


@pytest.mark.parametrize("size", [2, 9, 16, 32, 33, 65535])
def test_fanout_and_tied_neighbors(size):
    # More than one partial level, repeated keys, and a zero-height extent.
    xs = np.repeat(np.arange(-12, 13), 97)
    boxes = np.column_stack([xs, np.zeros_like(xs), xs + 1, np.zeros_like(xs)])
    tree = Flatbush.load(boxes.astype(float), size)
    assert Flatbush.from_bytes(tree.data).data == tree.data
    distances = np.hypot(np.maximum.reduce([xs, -xs - 1, np.zeros_like(xs)]), 3)
    order = np.argsort(distances, kind="stable")
    for k in [0, 1, 5, 16, 17, len(xs) + 1]:
        for radius in [np.nextafter(3.0, 0.0), 3.0, 5.0, np.inf]:
            expected = order[distances[order] <= radius][:k]
            assert tree.neighbors(0, 3, k, radius) == expected.tolist()
    for lo, hi in [(-12, 13), (-3, 7), (-1, -1), (14, 20)]:
        ids = np.flatnonzero((xs <= hi) & (xs + 1 >= lo)).tolist()
        assert sorted(tree.search(lo, 0, hi, 0)) == ids
        assert tree.collides(lo, 0, hi, 0) == bool(ids)
        odd = tree.search((lo, 0, hi, 0), lambda i: i % 2)
        assert sorted(odd) == [i for i in ids if i % 2]


@pytest.mark.parametrize("fanout", [11, 12, 13, 14, 15, 16, 32])
def test_search_order_and_early_exit(fanout):
    xy = np.random.default_rng(169).random((1703, 2))
    t = Flatbush.load(xy, fanout)
    # A full traversal gives the leaf order independently of partial scans.
    order = t.search(t.bounds)
    assert sorted(order) == list(range(len(xy)))
    window = (0.1, 0.1, 0.9, 0.9)
    inside = ((xy >= 0.1) & (xy <= 0.9)).all(axis=1)
    expected = [i for i in order if inside[i]]
    assert t.search(window) == expected
    ids, offsets = t.search_batch([window])
    assert ids.tolist() == expected and offsets.tolist() == [0, len(expected)]
    calls = []

    def select(i):
        calls.append(i)
        return i == expected[12]

    assert t.collides(window, select)
    assert calls == expected[:13]
    calls.clear()
    assert t.search(window, select) == [expected[12]]
    assert calls == expected


def test_nested_neighbor_filters_and_errors():
    t = Flatbush.load([(i, 0) for i in range(300)], 4)

    def accept(i):
        assert t.neighbors(299, 0, 1) == [299]
        return i % 2

    assert t.neighbors(0, 0, 4, filter_fn=accept) == [1, 3, 5, 7]
    with pytest.raises(ZeroDivisionError):
        t.neighbors(0, 0, 1, filter_fn=lambda i: 1 / i)
    assert t.neighbors(0, 0, 1) == [0]


def test_invalid_leaves_and_untrusted_parents():
    t = Flatbush.load([(i, i) for i in range(10)])
    data = bytearray(t.data)
    struct.pack_into("=d", data, 8, float("nan"))
    with pytest.raises(ValueError):
        Flatbush.from_bytes(bytes(data))
    ids = 8 + 32 * 11
    data = bytearray(t.data)
    struct.pack_into("=H", data, ids, 1)
    with pytest.raises(ValueError):
        Flatbush.from_bytes(bytes(data))
    data = bytearray(t.data)
    struct.pack_into("=d", data, 8 + 32 * 10, float("nan"))
    struct.pack_into("=H", data, ids + 20, 65535)
    assert Flatbush.from_bytes(bytes(data)).data == t.data


@pytest.mark.parametrize("n", [1, 127, 128, 2047, 2048, 2049, 16501])
def test_batch_matches_individual_searches(n):
    rng = np.random.default_rng(n)
    lo = rng.random((n, 2))
    lo[-1] += 1e8
    data = np.column_stack((lo, lo + 0.02))
    t = Flatbush.load(data, node_size=5)
    xy = rng.random((32, 2))
    windows = np.vstack(
        [np.column_stack((xy, xy + 0.1)), [-1, -1, 2, 2], [-3, -3, -2, -2], data[-1]]
    )[::-1]
    ids, offsets = t.search_batch(windows)
    assert ids.dtype == offsets.dtype == np.intp
    assert offsets.tolist()[0] == 0 and offsets[-1] == len(ids)
    assert offsets.shape == (len(windows) + 1,)
    for i, q in enumerate(windows):
        hits = ids[offsets[i] : offsets[i + 1]].tolist()
        assert hits == t.search(q)
        mask = ((data[:, :2] <= q[2:]) & (data[:, 2:] >= q[:2])).all(axis=1)
        assert sorted(hits) == np.flatnonzero(mask).tolist()
    # Results outlive the Python tree and the buffers supplied by its caller.
    del t, windows, data
    assert ids[0] == n - 1
    assert offsets[1] == offsets[2] == 1


def test_batch_empty_inputs_validation_and_snapshots():
    t = Flatbush(2)
    with pytest.raises(RuntimeError):
        t.search_batch([])
    t.add_all([[1, 2], [2, 3]])
    t.finish()
    for boxes, expected in [([], [0]), ([(3, 4)], [0, 0]), (np.empty((0, 4)), [0])]:
        ids, offsets = t.search_batch(boxes)
        assert ids.shape == (0,) and ids.dtype == np.intp
        assert offsets.tolist() == expected
    for invalid in [[[0, 0, 1]], [(float("nan"), 0)], [(1, 0, 0, 1)]]:
        with pytest.raises(ValueError):
            t.search_batch(np.array(invalid, dtype=float))
    ids, offsets = t.search_batch(iter([ns.Point(1, 2), ns.box(0, 0, 4, 4)]))
    assert ids.tolist() == [0, 0, 1] and offsets.tolist() == [0, 1, 3]
    ids[0] = 1
    assert t.search(1, 2, 1, 2) == [0]


@pytest.mark.parametrize("scale", [1e-317, 1.0, 1e306])
def test_extreme_bounds_and_stable_ties(scale):
    x = np.repeat(np.arange(-15, 16), 11) * scale
    np.random.default_rng(27).shuffle(x)
    coords = np.column_stack((x, np.zeros(len(x))))
    tree = Flatbush.load(coords)
    ids = np.flatnonzero(np.abs(x) <= scale).tolist()
    order = np.argsort(np.abs(x), kind="stable")
    for index in (tree, Flatbush.from_bytes(tree.data)):
        assert sorted(index.search(-scale, 0, scale, 0)) == ids
        for k in [1, 12, 17, len(x)]:
            assert index.neighbors(0, 0, k) == order[:k].tolist()


def test_mutable_order_after_deletes_and_block_merges():
    rng = np.random.default_rng(22)
    xy = rng.integers(-5, 6, (513, 2))
    points = [
        dict(minX=x, minY=y, maxX=x, maxY=y, id=i)
        for i, (x, y) in enumerate(xy.tolist())
    ]
    tree = RBush(5).load(points[:200])
    live = np.ones(len(points), dtype=bool)
    for i in range(0, 200, 3):
        live[i] = False
        tree.remove(points[i])
    for row in points[200:400]:
        tree.insert(row)
    for end in [400, 513]:
        if end > 400:
            tree.load(points[400:])
        ids = np.flatnonzero(live[:end])
        assert [row["id"] for row in tree.all()] == ids.tolist()
        hits = ids[(np.abs(xy[ids]) <= 2).all(axis=1)]
        assert sorted(row["id"] for row in tree.search(-2, -2, 2, 2)) == hits.tolist()
        d = (xy[ids] ** 2).sum(axis=1)
        expected = ids[np.argsort(d, kind="stable")[:16]]
        assert [row["id"] for row in tree.neighbors(0, 0, 16)] == expected.tolist()
