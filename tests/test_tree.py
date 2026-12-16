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
