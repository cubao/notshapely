import json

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
