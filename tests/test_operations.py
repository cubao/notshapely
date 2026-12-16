import math

import pytest
import shapely as sh
from shapely.geometry import shape

import notshapely as ns


def square(x=0):
    return ns.Polygon([[[x, 0], [x + 2, 0], [x + 2, 2], [x, 2], [x, 0]]])


cases = [
    ns.Point(1, 1, 9),
    ns.MultiPoint([[1, 1], [2, 3]]),
    ns.LineString([[0, 0], [3, 4]]),
    ns.MultiLineString([[[0, 0], [1, 1]], [[3, 4], [5, 6]]]),
    square(),
    ns.MultiPolygon([square().coordinates(), square(4).coordinates()]),
    ns.Polygon(
        [
            square().coordinates()[0],
            [[0.5, 0.5], [1, 0.5], [1, 1], [0.5, 1], [0.5, 0.5]],
        ]
    ),
]


@pytest.mark.parametrize("g", cases)
def test_measurements(g):
    oracle = shape(g)
    f = ns.Feature(g, {"name": "example"})
    for obj in (g, f, f.geometry(), ns.GeoJSON(g.to_dict())):
        for name in ("area", "length", "bounds", "is_valid", "is_empty"):
            expected = getattr(oracle, name)
            assert getattr(obj, name) == pytest.approx(expected)
            assert getattr(ns, name)(obj) == pytest.approx(expected)
        for name in ("centroid", "envelope", "convex_hull"):
            expected = getattr(oracle, name)
            for out in (getattr(obj, name), getattr(ns, name)(obj)):
                assert isinstance(out, ns.Geometry)
                assert shape(out).hausdorff_distance(expected) < 1e-10


@pytest.mark.parametrize("a", cases)
@pytest.mark.parametrize("b", cases)
def test_predicates(a, b):
    left, right = shape(a), shape(b)
    f, g = ns.Feature(a), ns.Feature(b)
    for name in (
        "distance",
        "intersects",
        "disjoint",
        "contains",
        "covers",
        "within",
        "covered_by",
        "equals",
    ):
        expected = getattr(sh, name)(left, right)
        assert getattr(ns, name)(f, g) == pytest.approx(expected), name
        assert getattr(f.geometry(), name)(g) == pytest.approx(expected), name


@pytest.mark.parametrize(
    "a,b",
    [
        (square(), square(1)),
        (square(), square(2)),
        (square(), square(5)),
        (ns.Point(1, 1), square()),
        (ns.LineString([[-1, 1], [3, 1]]), square()),
        (ns.LineString([[0, 0], [2, 2]]), ns.LineString([[0, 2], [2, 0]])),
    ],
)
@pytest.mark.parametrize(
    "name", ["intersection", "union", "difference", "symmetric_difference"]
)
def test_overlay(a, b, name):
    expected = getattr(sh, name)(shape(a), shape(b))
    for out in (getattr(ns, name)(ns.Feature(a), b), getattr(a, name)(ns.Feature(b))):
        assert isinstance(out, ns.Geometry)
        assert shape(out).equals(expected)


def test_invalidation():
    p = square()
    assert p.area == 4
    f = ns.Feature(p)
    old = f.geometry()
    assert f.area == old.area == 4
    p.coordinates([[[0, 0], [1, 0], [0, 1], [0, 0]]])
    assert p.area == 0.5
    f.properties({"x": 1}).geometry(p)
    assert f.area == 0.5 and old.area == 4
    for fmt in ("json", "msgpack", "geobuf"):
        getattr(f, "from_" + fmt)(getattr(ns.Feature(square(3)), "to_" + fmt)())
        assert f.bounds == (3, 0, 5, 2)
        f.geometry(p)
        assert f.bounds == (0, 0, 1, 1)
    assert math.isnan(ns.Point().distance(p))
    assert ns.Point().centroid.is_empty
    assert ns.GeometryCollection([square(), ns.Point(8, 9)]).bounds == (0, 0, 8, 9)


def test_collection_types():
    a, b = ns.Point(0, 0), ns.Point(1, 1)
    assert isinstance(a.union(b), ns.MultiPoint)
    assert isinstance(square().union(square(4)), ns.MultiPolygon)
    c = ns.GeometryCollection([a, b])
    assert c.contains(a)
    assert c.equals(a.union(b))
    assert isinstance(c.convex_hull, ns.LineString)
    assert isinstance(ns.Point().difference(b), ns.Point)
    assert isinstance(square().intersection(square(2)), ns.LineString)
