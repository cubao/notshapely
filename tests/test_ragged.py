import notshapely as ns
import shapely as sh
import numpy as np
import pytest


@pytest.mark.parametrize(
    "items",
    [
        [ns.Point(1, 2), ns.Point(), ns.Point(1, 2, 3)],
        [ns.Point(1, 2), ns.MultiPoint([[1, 1], [3, 4]])],
        [ns.LineString([(0, 0), (3, 4)]), ns.LineString()],
        [ns.MultiLineString([[(0, 0), (3, 4)]]), ns.LineString([(1, 2), (3, 4)])],
        [ns.box(0, 0, 2, 2), ns.Polygon()],
        [ns.MultiPolygon([ns.box(1, 1, 2, 2), ns.box(4, 4, 6, 6)]), ns.MultiPolygon()],
    ],
)
def test_ragged(items):
    ref = [sh.from_wkb(g.wkb) for g in items]
    typ, coords, offsets = ns.to_ragged_array(items)
    expected = sh.to_ragged_array(ref)
    assert typ == expected[0]
    np.testing.assert_equal(coords, expected[1])
    assert len(offsets) == len(expected[2])
    for a, b in zip(offsets, expected[2]):
        np.testing.assert_equal(a, b)
    decoded = ns.from_ragged_array(typ, coords, offsets)
    assert all(ns.equals(items, decoded))


def test_transform():
    p = ns.box(0, 0, 3, 4)
    assert p.area == 12
    assert ns.transform(p, lambda x: x * 2).area == 48
    assert p.area == 12
    out = ns.transform([p], lambda x, y: (x + 1, y - 2), interleaved=False)
    assert out[0].bounds == (1, -2, 4, 2)
    line = ns.LineString([(0, 0), (1, 2), (3, 4)])
    assert ns.transform_coordseq(line, lambda x: x[::2]).coordinates() == [
        [0, 0],
        [3, 4],
    ]
    assert ns.transform(ns.Point(1, 2, 3), lambda x: x + 1, include_z=True).z == 4


def test_empty():
    pts = ns.empty((2, 2), ns.GeometryType.POINT)
    assert ns.is_empty(pts).all()
    assert pts[0, 0] is not pts[0, 1]
    assert ns.empty(2).tolist() == [None, None]
    with pytest.raises(ValueError):
        ns.from_ragged_array(1, [[1, 2]], ([0, 3],))
