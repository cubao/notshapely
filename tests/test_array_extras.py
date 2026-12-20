import numpy as np
import pytest

import notshapely as ns
from notshapely import extras as ex


def test_array_hulls_keep_original_rows():
    points = np.array([[0, 0], [3, 0], [3, 3], [0, 3], [1, 0.2], [1.5, 1]])
    xyz = np.column_stack((points, np.arange(len(points)))).astype("f")
    outer = ex.convex_hull_indexes(points)
    assert outer.dtype == np.int32
    assert outer.tolist() == [0, 3, 2, 1]
    inner = ex.concave_hull_indexes(points)
    assert inner.tolist() == [5, 4, 0, 3, 2, 1]
    for opts in [{"length_threshold": 4}, {"concavity": np.inf}]:
        np.testing.assert_array_equal(ex.concave_hull_indexes(points, **opts), outer)
    for seed in [outer, outer.tolist(), np.r_[outer, outer[0]]]:
        np.testing.assert_array_equal(
            ex.concave_hull_indexes(points, convex_hull_indexes=seed), inner
        )
    for fn, ids in [(ex.convex_hull, outer), (ex.concave_hull, inner)]:
        out = fn(np.asfortranarray(xyz))
        assert out.dtype == xyz.dtype
        np.testing.assert_array_equal(out, xyz[ids])
        rows = tuple(map(tuple, xyz))
        assert fn(rows) == fn(list(rows)) == [rows[i] for i in ids]
        assert fn([]) == []
        assert fn(np.empty((0, 3))).shape == (0, 3)
    assert isinstance(ns.MultiPoint(points).convex_hull, ns.Polygon)
    assert not hasattr(ns.GeoJSON, "convex_hull_indexes")


def test_hull_options_and_predicates():
    p = [(1, 0), (0, 0), (3, 0), (3, 3), (0, 3), (1.5, 1.5), (0, 1.5)]
    assert ex.convex_hull_indexes(p, include_colinear=True).tolist() == [
        1,
        6,
        4,
        3,
        2,
        0,
    ]
    assert ex.convex_hull_indexes(p, order_only=True).tolist() == [1, 6, 4, 5, 3, 0, 2]
    assert ex.convex_hull_indexes(
        p, order_only=True, include_colinear=True
    ).tolist() == [1, 6, 4, 5, 3, 2, 0]
    assert ex.orientation(p[1], p[2], p[3]) == 1
    assert ex.orientation(p[3], p[2], p[1]) == -1
    assert ex.clockwise(p[3], p[2], p[1])
    assert ex.orientation(*p[:3]) == 0 and ex.colinear(*p[:3])
    assert not ex.clockwise(*p[:3])
    assert ex.clockwise(*p[:3], include_colinear=True)


def test_degenerate_hulls_and_validation():
    for fn in (ex.convex_hull_indexes, ex.concave_hull_indexes):
        assert fn([]).size == 0
        assert fn([[4, 5]]).tolist() == [0]
        assert fn([[1, 1], [1, 1]]).tolist() == [0]
        assert fn([[1, 1], [3, 3], [0, 0], [1, 1]]).tolist() == [2, 1]
        for bad in [[1, 2], [[1]], [[1, np.nan]], [[np.inf, 0]]]:
            with pytest.raises(ValueError):
                fn(bad)
    p = [[0, 0], [1, 0], [0, 1]]
    for seed in [[], [0, 1], [0, 1, 1], [-1, 1, 2], [0, 1, 3]]:
        with pytest.raises(ValueError):
            ex.concave_hull_indexes(p, convex_hull_indexes=seed)
    for kwargs in [{"concavity": np.nan}, {"length_threshold": -1}]:
        with pytest.raises(ValueError):
            ex.concave_hull_indexes(p, **kwargs)


def test_wgs84_hulls():
    pts = np.random.default_rng(42).uniform(
        [115, 55, -10], [115.01, 55.01, 40], (200, 3)
    )
    local = ex.wgs84_to_east_north(pts)
    np.testing.assert_allclose(local, ex.lla2enu_cheap(pts)[:, :2], atol=1e-10)
    ids = ex.concave_hull_indexes(local, length_threshold=120)
    np.testing.assert_array_equal(
        ex.concave_hull(pts, is_wgs84=True, length_threshold=120), pts[ids]
    )


@pytest.mark.parametrize("dim", [2, 3])
def test_densify(dim):
    p = np.array([[0, 0, 0], [0, 0, 0], [3, 4, 12], [4, 4, 12]])[:, :dim]
    expected = np.vstack([np.linspace(p[1], p[2], 3 if dim == 2 else 6), p[3]])
    np.testing.assert_allclose(ex.densify_polyline(p.tolist(), max_gap=3), expected)
    for v in [p[:0], p[:1], p]:
        out = ex.densify_polyline(v, max_gap=0)
        np.testing.assert_array_equal(out, v)
        assert not np.shares_memory(out, v)
    with pytest.raises((ValueError, RuntimeError, OverflowError)):
        ex.densify_polyline(p, 1e-30)
    with pytest.raises(ValueError):
        ex.densify_polyline(p, np.nan)


def test_ecef_axes_and_transform_direction():
    a = 6378137
    np.testing.assert_allclose(ex.lla2ecef(0, 0, 0), [a, 0, 0])
    np.testing.assert_allclose(ex.ecef2lla(0, a, 0), [90, 0, 0], atol=1e-9)
    np.testing.assert_allclose(
        ex.lla2ecef(0, 90, 0), [0, 0, 6356752.31424518], rtol=0, atol=1e-8
    )
    anchor = (0, 0, 10)
    T = ex.T_ecef_enu(anchor)
    np.testing.assert_array_equal(T, ex.T_ecef_enu(*anchor))
    np.testing.assert_array_equal(T[:3, :3], ex.R_ecef_enu(*anchor[:2]))
    enu = np.eye(3)
    ecef = np.array([[a + 10, 1, 0], [a + 10, 0, 1], [a + 11, 0, 0]])
    np.testing.assert_array_equal(ex.enu2ecef(enu, anchor_lla=anchor), ecef)
    np.testing.assert_array_equal(ex.ecef2enu(ecef, anchor_lla=anchor), enu)
    np.testing.assert_array_equal(ex.apply_transform(T, enu), ecef)
    assert ex.apply_transform_inplace(T, enu, batch_size=2) is None
    np.testing.assert_array_equal(enu, ecef)


@pytest.mark.parametrize("cheap", [True, False])
def test_crs_roundtrip(cheap):
    lla = np.array(
        [[121.5, 31.2, 14.2], [121.505, 31.223, 84.5], [121.499, 31.2, -12.3]]
    )[::-1]
    xyz = ex.lla2ecef(lla)
    np.testing.assert_allclose(ex.ecef2lla(xyz), lla, atol=1e-8, rtol=0)
    opts = dict(anchor_lla=lla[0].tolist(), cheap_ruler=cheap)
    enu = ex.lla2enu(lla.tolist(), cheap_ruler=cheap)
    np.testing.assert_allclose(ex.enu2lla(enu, **opts), lla, rtol=0, atol=1e-8)
    np.testing.assert_allclose(
        ex.ecef2enu(xyz, cheap_ruler=cheap), enu, rtol=0, atol=1e-8
    )
    np.testing.assert_allclose(ex.enu2ecef(enu, **opts), xyz, rtol=0, atol=1e-8)
    if cheap:
        np.testing.assert_allclose(ex.lla2enu(lla), ex.lla2enu_cheap(lla))
        np.testing.assert_allclose(enu, (lla - lla[0]) * ex.cheap_ruler_k(lla[0, 1]))
    else:
        np.testing.assert_allclose(
            ex.apply_transform(ex.T_ecef_enu(lla[0]), enu), xyz, atol=1e-8, rtol=0
        )
    for fn in [ex.lla2enu, ex.ecef2enu, ex.enu2ecef, ex.enu2lla]:
        assert fn(lla[:0], **opts).shape == (0, 3)


def test_transform_validation():
    t = np.eye(4)
    x = np.eye(3)
    with pytest.raises(ValueError):
        ex.apply_transform_inplace(t, x, batch_size=0)
    for bad in [x.astype("f"), x[::-1], ns.Point(1, 2, 3).as_numpy()]:
        with pytest.raises(TypeError):
            ex.apply_transform_inplace(t, bad)
    with pytest.raises(ValueError):
        ex.apply_transform(x, x)
    with pytest.raises(ValueError):
        ex.lla2enu(x[:, :2])
    with pytest.raises(ValueError):
        ex.enu2lla(x, anchor_lla=[0, 0])
    with pytest.raises(ValueError):
        ex.ecef2lla(0, 0, 0)


def test_concave_duplicate_rows_and_nearby_edges():
    rng = np.random.default_rng(22)
    p = rng.random((1000, 2))
    ids = ex.concave_hull_indexes(p)
    doubled = np.repeat(p, 2, axis=0)
    np.testing.assert_array_equal(ex.concave_hull_indexes(doubled), 2 * ids)
    # Edges with a common endpoint are adjacent even when products in
    # the orientation determinant are rounded differently.
    small = np.random.default_rng(42).random((3, 5, 2))[-1]
    assert ex.concave_hull_indexes(small).tolist() == [4, 1, 0, 2, 3]


def test_fast_crossing_arrays():
    fc = pytest.importorskip("fast_crossing")
    rng = np.random.default_rng(824)
    lla = rng.uniform([-170, -85, -300], [170, 85, 900], (200, 3))
    ecef = fc.tf.lla2ecef(lla)
    np.testing.assert_allclose(ex.lla2ecef(lla), ecef, atol=3e-7, rtol=0)
    np.testing.assert_allclose(ex.ecef2lla(ecef), lla, atol=3e-7, rtol=0)
    np.testing.assert_allclose(
        ex.lla2enu(lla, cheap_ruler=False),
        fc.tf.lla2enu(lla, cheap_ruler=False),
        atol=6e-7,
        rtol=0,
    )
    np.testing.assert_allclose(
        ex.densify_polyline(lla, max_gap=80),
        fc.densify_polyline(lla, max_gap=80),
        atol=1e-12,
        rtol=0,
    )
