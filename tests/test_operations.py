import math

import numpy as np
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
    assert f.area == 0.5 and old.area == 0.5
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


def assert_measurements(obj, expected):
    for name in ("area", "length", "bounds"):
        value = getattr(expected, name)
        assert getattr(obj, name) == pytest.approx(value, nan_ok=True)
        assert getattr(ns, name)(obj) == pytest.approx(value, nan_ok=True)
    for point in (obj.centroid, ns.centroid(obj)):
        if expected.is_empty:
            assert point.is_empty
        else:
            assert point.coordinates() == pytest.approx(expected.centroid.coords[0])


@pytest.mark.parametrize(
    "wkt",
    [
        "POINT EMPTY",
        "LINESTRING (0 0, 3 4, 6 0)",
        "POLYGON ((0 0, 4 0, 4 4, 0 4, 0 0), (1 1, 1 2, 2 2, 2 1, 1 1))",
        "GEOMETRYCOLLECTION (POINT (10 9), POLYGON ((0 0, 4 0, 4 4, 0 0)))",
    ],
)
def test_measurement_cache_snapshots(wkt):
    f = ns.Feature(ns.from_wkt(wkt))
    expected = sh.from_wkt(wkt)
    snapshot = f.geometry()
    assert_measurements(f, expected)
    assert not ns.is_prepared(f)
    ns.prepare(f)
    f.properties({"new": 1}).id(7).custom_properties({"source": "test"})
    assert ns.is_prepared(snapshot)
    returned = f.centroid
    returned.coordinates([99, 100])
    assert_measurements(snapshot, expected)
    assert_measurements(f, expected)
    ns.destroy_prepared(snapshot)
    assert not ns.is_prepared(f)
    assert_measurements(f, expected)
    f.geometry(ns.Point(-1, 2))
    assert_measurements(f, sh.Point(-1, 2))
    assert_measurements(snapshot, sh.Point(-1, 2))


@pytest.mark.parametrize("method", ["set_coordinates", "affine", "transform"])
def test_measurements_after_coordinate_update(method):
    before = "GEOMETRYCOLLECTION (POLYGON ((0 0, 2 0, 2 1, 0 1, 0 0)), POINT (3 1))"
    after = "GEOMETRYCOLLECTION (POLYGON ((5 1, 9 1, 9 4, 5 4, 5 1)), POINT (11 4))"
    f = ns.Feature(ns.from_wkt(before))
    old = f.geometry()
    ns.prepare(f)
    assert_measurements(f, sh.from_wkt(before))
    if method == "set_coordinates":
        f.set_coordinates(ns.from_wkt(after).as_numpy()[:, :2])
    elif method == "affine":
        f.affine([[2, 0, 0, 5], [0, 3, 0, 1], [0, 0, 1, 0], [0, 0, 0, 1]])
    else:
        f.transform(lambda p: p * [2, 3, 1] + [5, 1, 0])
    assert not ns.is_prepared(f)
    assert not ns.is_prepared(old)
    assert_measurements(f, sh.from_wkt(after))
    assert_measurements(old, sh.from_wkt(after))


@pytest.mark.parametrize(
    "wkt",
    [
        "POLYGON ((1000000000 1000000000,1000000000 1000000004,1000000004 1000000004,1000000004 1000000000,1000000000 1000000000),(1000000001 1000000001,1000000001 1000000002,1000000002 1000000002,1000000002 1000000001,1000000001 1000000001))",
        "GEOMETRYCOLLECTION (POINT EMPTY,LINESTRING EMPTY,POLYGON EMPTY)",
        "GEOMETRYCOLLECTION (MULTILINESTRING ((0 0,1 1),(2 3,3 4)),MULTIPOLYGON (((1 1,1 3,3 4,1 1)),((4 5,6 7,7 5,4 5))),POINT (-2 -3))",
    ],
)
def test_measure_without_prepared_shape(wkt):
    feature, expected = ns.Feature(ns.from_wkt(wkt)), sh.from_wkt(wkt)
    for op in (lambda x: None, ns.prepare, ns.destroy_prepared):
        op(feature)
        assert feature.is_empty == expected.is_empty
        assert feature.area == pytest.approx(expected.area)
        assert feature.length == pytest.approx(expected.length)
        np.testing.assert_allclose(feature.bounds, expected.bounds)


@pytest.mark.parametrize(
    "left",
    [
        "POLYGON ((1 0,.7071067811865476 -.7071067811865475,0 -1,-.7071067811865475 -.7071067811865476,-1 0,-.7071067811865477 .7071067811865475,0 1,.7071067811865474 .7071067811865477,1 0))",
        "POLYGON ((-1 -1,-1 1,1 1,1 -1,-1 -1),(-.5 -.5,.5 -.5,.5 .5,-.5 .5,-.5 -.5))",
        "MULTIPOLYGON (((0 0,0 1,1 1,1 0,0 0)),((2 0,2 1,3 1,3 0,2 0)))",
    ],
)
def test_areal_overlays_match_shared_crossings(left):
    for right in [
        "POLYGON ((1.2 .1,1.2 1.1,.2 1.1,.2 .1,1.2 .1))",
        "POLYGON ((1 0,1 1,2 1,2 0,1 0))",
        left,
    ]:
        a, b = map(ns.from_wkt, [left, right])
        p, q = map(sh.from_wkt, [left, right])
        for op in ["union", "difference", "symmetric_difference"]:
            actual = sh.from_wkb(getattr(ns, op)(ns.Feature(a), b).wkb)
            expected = getattr(sh, op)(p, q)
            assert actual.is_valid
            assert actual.symmetric_difference(expected).area < 1e-12


def test_symmetric_difference_many_crossings():
    rng = np.random.default_rng(31203)

    def polygon(center, directions):
        radii = rng.uniform(0.5, 1, (len(directions), 1))
        ring = center + radii * directions
        coords = ", ".join(f"{x} {y}" for x, y in np.vstack([ring, ring[0]]))
        return f"POLYGON (({coords}))"

    for _ in range(32):
        count = rng.integers(5, 30)
        offset = rng.uniform(-0.75, 0.75, size=2)
        angle = np.arange(count) * (2 * np.pi / count)
        directions = np.column_stack((np.sin(angle), np.cos(angle)))
        pair = [polygon(0, directions), polygon(offset, directions)]
        a, b = map(ns.from_wkt, pair)
        left, right = map(sh.from_wkt, pair)
        result = sh.from_wkb((a ^ b).wkb)
        assert result.is_valid
        assert result.symmetric_difference(left ^ right).area < 1e-9


@pytest.mark.parametrize("api", ["dwithin", "equals_exact"])
@pytest.mark.parametrize(
    "layout", ["float", "int", "dense", "strided", "unaligned", "empty"]
)
def test_threshold_buffers(api, layout):
    limits = np.array([0.0, 0.5, 1.0, 1.5, 2.0, 3.0])
    if layout == "float":
        limits = 1.0
    elif layout == "int":
        limits = 1
    elif layout == "strided":
        limits = limits[::-1]
    elif layout == "unaligned":
        buf = bytearray(limits.nbytes + 1)
        view = np.frombuffer(buf, dtype=np.float64, offset=1)
        view[:] = limits
        limits = view
    elif layout == "empty":
        limits = limits[:0]

    def evaluate(lib, reverse):
        q = lib.from_wkt("POINT (0 0)")
        a = lib.from_wkt(
            [
                "POINT (0 0)",
                "POINT (1 0)",
                None,
                "POINT EMPTY",
                "POINT (2 0)",
                "POINT (-2 0)",
            ]
        )
        if layout == "empty":
            a = a[:0]
        return (
            getattr(lib, api)(q, a, limits)
            if reverse
            else getattr(lib, api)(a, q, limits)
        )

    for reverse in [True, False]:
        actual = evaluate(ns, reverse)
        assert actual.dtype == np.bool_
        np.testing.assert_array_equal(actual, evaluate(sh, reverse))
