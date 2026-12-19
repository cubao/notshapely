import numpy as np
import pytest
import shapely as sh

import notshapely as ns
from notshapely.geometry import Point, box, shape, mapping
from notshapely.strtree import STRtree


def test_tree():
    items = [Point(0, 0), Point(), None, Point(1, 1), Point(2, 2)]
    tree = STRtree(items)
    assert len(tree) == 3
    assert tree.geometries[2] is None
    items[0].coordinates([99, 99])
    np.testing.assert_equal(tree.query(box(0, 0, 1, 1)), [0, 3])
    np.testing.assert_equal(
        tree.query(
            [ns.Feature(box(-1, -1, 0.5, 0.5)), Point(1, 1)], predicate="intersects"
        ),
        [[0, 1], [0, 3]],
    )
    np.testing.assert_equal(tree.query(Point(1, 1), "dwithin", 1.5), [0, 3, 4])
    assert tree.nearest(Point(1.4, 1.4)) == 3
    np.testing.assert_equal(tree.nearest([Point(0, 0), Point(2, 2)]), [0, 4])
    idx, d = tree.query_nearest(Point(1, 1), exclusive=True, return_distance=True)
    np.testing.assert_equal(idx, [0, 4])
    np.testing.assert_allclose(d, [2**0.5] * 2)
    assert tree.query_nearest(Point(9, 9), max_distance=0.1).size == 0
    assert STRtree([]).nearest(Point(0, 0)) is None
    with pytest.raises(ValueError):
        tree.nearest(None)


def test_tree_random():
    rng = np.random.default_rng(4)
    points = rng.normal(size=(200, 2))
    query = rng.normal(size=(30, 2))
    tree = ns.STRtree(ns.points(points))
    oracle = sh.STRtree(sh.points(points))
    np.testing.assert_equal(
        tree.nearest(ns.points(query)), oracle.nearest(sh.points(query))
    )
    a, b = tree.query(ns.points(query), predicate="dwithin", distance=0.3)
    c, d = oracle.query(sh.points(query), predicate="dwithin", distance=0.3)
    assert set(zip(a, b)) == set(zip(c, d))


def test_operators():
    p = Point(1, 2, 3)
    assert p.coords[0] == (1, 2, 3)
    assert str(p) == "POINT Z (1 2 3)"
    assert shape(mapping(p)) == p
    assert shape(sh.Point(1, 2)).equals(p)
    assert not Point()
    a, b = box(0, 0, 2, 2), box(1, 0, 3, 2)
    assert (a & b).area == 2
    assert (a | b).area == 6
    assert (a - b).area == 2
    assert (a ^ b).area == 4
    assert a.equals_exact(a.reverse(), normalize=True)


@pytest.mark.parametrize("predicate", [None, "intersects", "covers", "contains"])
def test_tree_order_and_rectangle_boundaries(predicate):
    # More than 256 hits, gaps across machine words, duplicates and edge points.
    xy = np.random.default_rng(7).integers(0, 9, size=(601, 2))
    items = list(ns.points(xy))
    items[31] = ns.Feature(items[31])
    items[64] = None
    items[511] = ns.Point()
    tree = ns.STRtree(items)
    for wkt in [
        "POLYGON ((0 0,8 0,8 8,0 8,0 0))",
        "POLYGON ((8 8,8 0,0 0,0 8,8 8))",
        "POLYGON ((0 0,8 0,8 8,0 8,0 0),(2 2,2 5,5 5,5 2,2 2))",
        "POLYGON ((0 0,8 0,6 8,2 8,0 0))",
        "POLYGON ((4 0,8 4,4 8,0 4,4 0))",
    ]:
        query = ns.Feature(ns.from_wkt(wkt))
        ref = sh.from_wkt(wkt)
        mask = getattr(sh, predicate or "intersects")(
            ref if predicate else ref.envelope, sh.points(xy)
        )
        mask[[64, 511]] = False
        expected = np.flatnonzero(mask)
        ids = tree.query(query, predicate)
        assert ids.dtype == np.intp
        np.testing.assert_array_equal(ids, expected)
        pairs = tree.query([None, query, ns.Point(), query], predicate)
        assert pairs.dtype == np.intp and pairs.flags.c_contiguous
        np.testing.assert_array_equal(
            pairs, [np.repeat([1, 3], len(ids)), np.tile(expected, 2)]
        )
        ids[:] = -1
        np.testing.assert_array_equal(tree.query(query, predicate), expected)


def test_tree_mixed_and_empty_results():
    tree = ns.STRtree([Point(0, 0), ns.LineString([[0, 4], [4, 0]])])
    query = box(0, 0, 1, 1)
    np.testing.assert_array_equal(tree.query(query), [0, 1])
    for predicate in ("intersects", "covers"):
        np.testing.assert_array_equal(tree.query(query, predicate), [0])
    for empty in [[], [None], [Point()]]:
        idx, dist = tree.query_nearest(empty, return_distance=True)
        assert idx.shape == (2, 0) and idx.dtype == np.intp
        assert dist.shape == (0,) and dist.dtype == np.float64
        assert tree.query(empty).shape == (2, 0)
    q = ns.points(np.array([[[0, 1], [0, 4]], [[4, 0], [0, 0]]]))
    result = tree.nearest(q[:, ::-1])
    np.testing.assert_array_equal(result, [[1, 0], [0, 1]])
    assert result.dtype == np.intp
