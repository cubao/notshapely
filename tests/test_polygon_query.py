import numpy as np
import pytest
import shapely as sh
from shapely.geometry import shape

import notshapely as ns


@pytest.mark.parametrize("multi", [False, True])
def test_crossing(multi):
    outer = ns.Polygon(
        [(0, 0), (0, 9), (10, 10), (10, 0)], [[(1, 1), (2, 1), (2, 2), (1, 2)]]
    )
    g = ns.MultiPolygon([outer, ns.box(11, 0, 12, 2)]) if multi else outer
    oracle = shape(g)
    pts = np.vstack(
        [
            np.random.default_rng(42).uniform(-1, 13, (2048, 2)),
            ns.get_coordinates(g),
            [
                [0, 5],
                [1, 1.5],
                [1.5, 1.5],
                [1, 2],
                [5, 9.5],
                [5, 0],
                [5, np.nextafter(0.0, 1.0)],
            ],
        ]
    )
    f = ns.Feature(g)
    for fn in ("contains_xy", "intersects_xy"):
        expected = getattr(sh, fn)(oracle, pts)
        np.testing.assert_equal(getattr(ns, fn)(f, pts), expected)
        np.testing.assert_equal(getattr(ns, fn)(g, pts[:, 0], pts[:, 1]), expected)
    for x, y in pts[-16:]:
        p = ns.Point(x, y)
        assert g.contains(p) == p.within(g) == bool(sh.contains_xy(oracle, x, y))
        assert (
            p.intersects(f)
            == f.covers(p)
            == p.covered_by(g)
            == bool(sh.intersects_xy(oracle, x, y))
        )


def test_buckets():
    t = np.arange(4096) * np.pi / 2048
    r = 2 + np.sin(13 * t)
    g = ns.Polygon(np.column_stack((r * np.cos(t), r * np.sin(t))))
    x = np.linspace(-3, 3, 151)
    y = x[:, None]
    np.testing.assert_equal(ns.contains_xy(g, x, y), sh.contains_xy(shape(g), x, y))
    assert not ns.contains_xy(g, np.nan, 0)
    assert ns.contains_xy(g, np.empty((0, 2))).shape == (0,)
    assert not ns.intersects_xy(ns.Polygon(), 1, 2)
    assert ns.intersects_xy(ns.Point(1, 2), [1, 2])
    assert ns.contains_xy(g, 0, 0)
    ns.prepare(g)
    f = ns.Feature(g)
    g.coordinates(ns.box(5, 5, 7, 7).coordinates())
    assert not ns.contains_xy(g, 0, 0) and ns.contains_xy(f, 0, 0)
    ns.destroy_prepared(f)
    assert ns.contains_xy(f, 0, 0)


@pytest.mark.parametrize("api", ["contains", "covers", "intersects"])
def test_rectangular_rings_and_hole_edges(api):
    text = (
        "MULTIPOLYGON (((0 0,0 8,8 8,8 0,0 0),"
        "(1 1,3 1,3 3,1 3,1 1),(4 2,4 5,7 5,7 2,4 2)),"
        "((9 0,12 0,10 8,9 0)))"
    )
    x, y = np.meshgrid(np.arange(-1, 14), np.arange(-1, 10))
    coords = np.column_stack([x.ravel(), y.ravel()])

    def evaluate(lib):
        polygon = lib.from_wkt(text)
        return getattr(lib, api)(polygon, lib.points(coords))

    np.testing.assert_array_equal(evaluate(ns), evaluate(sh))


def ring_wkt(n, radius, lobes=0):
    theta = np.arange(n) * (2 * np.pi / n)
    r = radius * (1 + 0.2 * np.sin(lobes * theta))
    xy = np.column_stack((r * np.cos(theta), r * np.sin(theta)))
    rows = [f"{x:.17g} {y:.17g}" for x, y in xy]
    # Include a zero-length edge in the middle and a true closing segment.
    rows.insert(n // 2, rows[n // 2])
    return "(" + ", ".join(rows + [rows[0]]) + ")"


@pytest.mark.parametrize("n", [31, 32, 126, 127, 513, 2049, 4096])
def test_indexed_polygon_distances(n):
    outer = ring_wkt(n, 5, 11)
    inner = ring_wkt(n, 2, 7)
    text = f"MULTIPOLYGON (({outer},{inner}),((7 0,8 0,8 1,7 1,7 0)))"
    probe = np.random.default_rng(n).uniform(-8, 8, (128, 2)).tolist()
    probe.extend([(0, 0), (5, 0), (2, 0), (4, 0), (7, 1), (7.5, 0.5), (9, 0)])
    probes = [f"POINT ({x:.17g} {y:.17g})" for x, y in probe]
    g, ref = ns.from_wkt(text), sh.from_wkt(text)
    actual, expected = ns.from_wkt(probes), sh.from_wkt(probes)
    distances = sh.distance(ref, expected)
    for obj in [g, ns.Feature(g)]:
        ns.destroy_prepared(obj)
        for point, want in zip(actual, distances):
            d = obj.distance(point)
            assert d == pytest.approx(want, rel=1e-12, abs=1e-13)
            assert point.distance(obj) == d
            assert obj.dwithin(point, d)
            assert not ns.dwithin(point, obj, np.nextafter(d, -np.inf))
        ns.prepare(obj)
        np.testing.assert_allclose(ns.distance(actual, obj), distances, atol=1e-13)
        np.testing.assert_array_equal(ns.intersects(obj, actual), distances == 0)
        np.testing.assert_array_equal(
            ns.contains(obj, actual), sh.contains(ref, expected)
        )


@pytest.mark.parametrize(
    "text",
    [
        "POLYGON EMPTY",
        "MULTIPOLYGON EMPTY",
        "POLYGON ((1 0,1 0,1 0,1 0))",
        "POLYGON Z ((0 0 1,0 7 2,8 7 3,8 0 4,0 0 5),(2 2 7,4 2 3,3 5 4,2 2 7))",
    ],
)
def test_polygon_distance_special_cases(text):
    for point in ["POINT EMPTY", "POINT (3 3)", "POINT (1 0)", "POINT (0 -1)"]:
        a, b = map(ns.from_wkt, (text, point))
        p, q = map(sh.from_wkt, (text, point))
        np.testing.assert_allclose(ns.distance(a, b), sh.distance(p, q))
        np.testing.assert_allclose(b.distance(a), q.distance(p))


def test_boundary_distance_snapshots_and_implicit_closure():
    text = f"POLYGON ({ring_wkt(2048, 5, 3)})"
    probe = "POINT (-6 -1)"
    original, point = map(ns.from_wkt, (text, probe))
    ref, q = map(sh.from_wkt, (text, probe))
    f = ns.Feature(original)
    saved = f.geometry()
    expected = ref.distance(q)
    assert f.distance(point) == pytest.approx(expected)
    tree = ns.STRtree([saved, f])
    f.geometry(ns.box(100, 100, 101, 101))
    original.coordinates(ns.box(-30, -30, -29, -29).coordinates())
    ns.destroy_prepared(saved)
    assert saved.distance(point) == pytest.approx(f.distance(point))
    assert f.distance(point) > 100 and original.distance(point) > 20
    ids, distances = tree.query_nearest(point, return_distance=True)
    np.testing.assert_array_equal(ids, [0, 1])
    np.testing.assert_allclose(distances, expected)
    np.testing.assert_array_equal(tree.query(point, "dwithin", distances[0]), ids)
    unclosed = ns.from_geojson('{"type":"Polygon","coordinates":[[[0,0],[2,0],[2,2]]]}')
    assert unclosed.distance(ns.Point(0, 1)) == pytest.approx(2**-0.5)


def test_distance_before_preparation_and_shared_cache():
    shell = ring_wkt(2050, 7, 7)
    hole = ring_wkt(282, 2, 5)
    text = f"POLYGON ({shell},{hole})"
    g, ref = ns.from_wkt(text), sh.from_wkt(text)
    probes = [
        f"POINT ({x:.17g} {y:.17g})"
        for x, y in np.random.default_rng(123).uniform(-8, 8, (128, 2))
    ]
    p, q = ns.from_wkt(probes), sh.from_wkt(probes)
    for first in [p[0], ns.Point(0, 0), ns.Point(20, 20)]:
        ns.destroy_prepared(g)
        assert np.isfinite(g.distance(first))
        assert not ns.is_prepared(g)
        np.testing.assert_array_equal(ns.contains(g, p), sh.contains(ref, q))
        np.testing.assert_allclose(ns.distance(g, p), sh.distance(ref, q), atol=1e-13)
        ns.prepare(g)
        assert ns.is_prepared(g)
        np.testing.assert_array_equal(ns.intersects(g, p), sh.intersects(ref, q))
