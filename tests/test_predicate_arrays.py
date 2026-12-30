import numpy as np
import pytest
import shapely as sh

import notshapely as ns


AREA = "POLYGON ((0 0, 4 0, 4 4, 0 4, 0 0), (1 1, 2 1, 2 2, 1 2, 1 1))"
SHAPES = [AREA, "LINESTRING (1 0, 1 4)", "POINT (1 1)", "POLYGON EMPTY", None]


@pytest.mark.parametrize("api", ["contains_xy", "intersects_xy"])
def test_xy_geometry_broadcast(api):
    geom, reference = ns.from_wkt(SHAPES), sh.from_wkt(SHAPES)
    geom[0] = ns.Feature(geom[0]).geometry()
    geom[1] = ns.Feature(geom[1])
    xy = np.array([[0, 0], [1, 1], [1, 2], [1.5, 1.5], [3, 3], [8, 8]])
    call, oracle = getattr(ns, api), getattr(sh, api)
    expected = oracle(reference[:, None], xy[:, 0], xy[:, 1])
    for actual in (call(geom[:, None], xy), call(geom[:, None], *xy.T)):
        assert actual.dtype == np.bool_ and actual.shape == (len(geom), len(xy))
        np.testing.assert_array_equal(actual, expected)
    np.testing.assert_array_equal(call(geom, 1, 1), oracle(reference, 1, 1))
    np.testing.assert_array_equal(call(None, xy), np.zeros(len(xy), dtype=bool))
    assert call(geom[:, None], np.empty((0, 2))).shape == (len(geom), 0)
    with pytest.raises(ValueError):
        call(geom, xy)


@pytest.mark.parametrize("api", ["contains_xy", "intersects_xy"])
def test_xy_buffers_and_scalar_shape(api):
    g = ns.Feature(ns.from_wkt(AREA))
    ref = sh.from_wkt(AREA)
    call, oracle = getattr(ns, api), getattr(sh, api)
    raw = np.ndarray((4, 6, 2), dtype=float, buffer=bytearray(385), offset=1)
    raw[:] = np.arange(raw.size).reshape(raw.shape) % 5
    raw[1, 2, 1] = np.nan
    raw.flags.writeable = False
    for a in [raw, raw.astype(">f8"), raw[::-1, ::2], raw[:0], np.asfortranarray(raw)]:
        expected = oracle(ref, a[..., 0], a[..., 1])
        np.testing.assert_array_equal(call(g, a), expected)
        np.testing.assert_array_equal(
            call(g.geometry(), a[..., 0], a[..., 1]), expected
        )
    assert np.isscalar(call(g, [1, 1]))
    assert np.isscalar(call(g, np.array(1), np.array(1)))
    assert call(g, [1], [1]).shape == (1,)
    with pytest.raises(ValueError):
        call(g, np.empty((0, 3)))


@pytest.mark.parametrize(
    "api", ["contains", "intersects", "covers", "within", "covered_by"]
)
def test_scalar_and_repeated_predicates(api):
    def invoke(lib):
        shapes = lib.from_wkt(SHAPES)
        points = lib.from_wkt([None, "POINT (1 1)", "POINT (3 3)", "POINT EMPTY"])
        a = np.broadcast_to(shapes[:, None, None], (5, 4, 4))
        b = points[None, ::-1, None]
        fn = getattr(lib, api)
        return fn(a[::-1, ::-1, ::2], b), fn(a[0, 0, :1].reshape(()), points[1])

    (actual, scalar), (expected, ref) = invoke(ns), invoke(sh)
    np.testing.assert_array_equal(actual, expected)
    assert np.isscalar(scalar) and scalar == ref


@pytest.mark.parametrize("api", ["distance", "dwithin", "equals_exact", "intersects"])
def test_object_array_strides(api):
    def evaluate(lib):
        items = lib.from_wkt(["POINT (0 0)", "POINT (1 2)", "POINT (2 3)", None])
        base = np.empty((3, 2, 4), dtype=object)
        base[:] = items
        left = base[::-1, ::-1, ::-2].transpose(0, 2, 1)
        right = items.reshape(2, 2).T
        left.flags.writeable = False
        args = [0.6] if api in {"dwithin", "equals_exact"} else []
        return getattr(lib, api)(left, right, *args)

    np.testing.assert_array_equal(evaluate(ns), evaluate(sh))


def test_strided_numeric_parameters_across_signal_checks():
    lines = ["LINESTRING (0 0, 2 2)", "LINESTRING (0 0, 4 0)"]
    params = np.array([[0.25, 0.5, 2.0], [0.75, 1.5, 2.0]], order="F")
    params.flags.writeable = False

    def check(lib):
        shapes = lib.from_wkt(lines)[:, None]
        point = lib.from_wkt("POINT (0.5 1.5)")
        return (
            lib.dwithin(shapes, point, params[::-1, ::-1]),
            lib.get_num_coordinates(lib.segmentize(shapes, params[0, ::-1])),
            lib.intersects_xy(shapes, params[0], params[::-1, ::-1]),
            lib.covers(shapes, lib.from_wkt(["POINT (2 2)", "POINT (1 0)", None])),
        )

    ns.setup_signal_checks(2)
    try:
        for actual, expected in zip(check(ns), check(sh)):
            np.testing.assert_array_equal(actual, expected)
    finally:
        ns.setup_signal_checks()
