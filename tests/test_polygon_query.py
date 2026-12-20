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
