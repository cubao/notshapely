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
@pytest.mark.parametrize("point_first", [False, True])
def test_scalar_and_repeated_predicates(api, point_first):
    def invoke(lib):
        shapes = lib.from_wkt(SHAPES)
        points = lib.from_wkt([None, "POINT (1 1)", "POINT (3 3)", "POINT EMPTY"])
        a = np.broadcast_to(shapes[:, None, None], (5, 4, 4))
        b = points[None, ::-1, None]

        def fn(left, right):
            op = getattr(lib, api)
            return op(right, left) if point_first else op(left, right)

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


@pytest.mark.parametrize("api", ["dwithin", "equals_exact"])
@pytest.mark.parametrize("dtype", ["float32", ">f8", "uint32", "int64", "bool"])
def test_broadcast_typed_thresholds(api, dtype):
    texts = ["POINT (0 0)", "POINT (0 2)", "POINT (3 4)", None]
    limits = np.arange(12).reshape(3, 4).astype(dtype)[::-1, ::-2]
    limits.flags.writeable = False

    def run(lib):
        points = lib.from_wkt(texts)[:, None, None]
        ref = lib.from_wkt("POINT (0 0)")
        return getattr(lib, api)(points, ref, limits)

    np.testing.assert_array_equal(run(ns), run(sh))


@pytest.mark.parametrize("api", ["dwithin", "equals_exact"])
def test_unaligned_thresholds_across_chunks(api):
    raw = np.ndarray(12, dtype="f8", buffer=bytearray(97), offset=1)
    raw[:] = [0, 1.5, 3, 4, 2, 1, 0, 3, 2, 5, 6, 1]
    raw.flags.writeable = False

    def run(lib, limits):
        items = lib.from_wkt(["POINT (0 2)", None, "POINT (3 4)"] * 4)
        target = lib.from_wkt("POINT (0 0)")
        return getattr(lib, api)(items.reshape(limits.shape), target, limits)

    ns.setup_signal_checks(3)
    try:
        for limits in (raw, raw[::-1], raw.reshape(3, 4), raw.reshape(4, 3).T):
            np.testing.assert_array_equal(run(ns, limits), run(sh, limits))
    finally:
        ns.setup_signal_checks()


@pytest.mark.parametrize("api", ["dwithin", "equals_exact"])
def test_threshold_callback_reloads_live_operands(api):
    source, target = ns.Point(0, 0), ns.Point(10, 0)
    items = ns.empty(2)
    items[0] = source
    calls = []

    class Update:
        def __float__(self):
            calls.append(True)
            items[0] = target
            return 0.5

    limits = np.array([Update(), Update()], dtype=object)
    np.testing.assert_equal(getattr(ns, api)(items, target, limits), [True, False])
    assert len(calls) == 1

    class Broken:
        def __float__(self):
            raise ValueError("invalid tolerance")

    with pytest.raises(ValueError, match="invalid tolerance"):
        getattr(ns, api)(items, target, [Broken()])


@pytest.mark.parametrize("api", ["area", "boundary", "length"])
def test_unary_chunks_handle_repeated_views(api):
    text = "POLYGON ((0 0, 3 0, 3 2, 0 0))"
    feature = ns.Feature(ns.from_wkt(text))
    views = ns.empty(3)
    views[0] = feature.geometry()
    views[1] = views[0]
    ns.setup_signal_checks(1)
    try:
        expected = getattr(sh, api)(sh.from_wkt([text, text, None]))
        result = getattr(ns, api)(views)
        if api == "boundary":
            for value, reference in zip(result[:2], expected[:2]):
                np.testing.assert_equal(
                    ns.get_coordinates(value), sh.get_coordinates(reference)
                )
            assert result[2] is None
        else:
            np.testing.assert_equal(result, expected)
    finally:
        ns.setup_signal_checks()


@pytest.mark.parametrize(
    "api",
    ["area", "length", "bounds", "is_empty", "get_type_id", "get_num_coordinates"],
)
def test_unary_numeric_readers_across_chunks(api):
    def run(lib):
        rows = np.empty(6, dtype=[("tag", "u1"), ("geometry", "O")])
        a = rows["geometry"]
        a[:] = lib.from_wkt(SHAPES + [None])
        if lib is ns:
            a[0] = ns.Feature(a[0])
            a[1] = ns.Feature(a[1]).geometry()
        a[-1] = a[0]
        a.flags.writeable = False
        views = (a.copy(), a[::-1], np.broadcast_to(a, (4, 6)).T, a.reshape(2, 3))
        return [getattr(lib, api)(view) for view in views]

    ns.setup_signal_checks(5)
    try:
        for actual, expected in zip(run(ns), run(sh)):
            assert actual.dtype == expected.dtype
            np.testing.assert_array_equal(actual, expected)
    finally:
        ns.setup_signal_checks()


@pytest.mark.parametrize("api", ["is_missing", "is_geometry", "is_valid_input"])
def test_input_predicates_follow_strides_and_accept_non_geometries(api):
    def inputs(lib):
        items = lib.from_wkt(["POINT (1 2)", None, "LINESTRING EMPTY", None])
        items[3] = {"type": "Point", "coordinates": [1, 2]}
        return np.broadcast_to(items[::-1], (13, 5, 4)).transpose(1, 2, 0)

    actual, expected = inputs(ns), inputs(sh)
    fn = getattr(ns, api)
    for a, b in [
        (actual, expected),
        (actual[:0], expected[:0]),
        (actual[:, ::-1, ::2], expected[:, ::-1, ::2]),
        (np.asfortranarray(actual), np.asfortranarray(expected)),
    ]:
        out = fn(a)
        assert out.dtype == np.bool_ and out.shape == a.shape
        np.testing.assert_array_equal(out, getattr(sh, api)(b))

    for i in range(4):
        a, b = actual[0, i, 0], expected[0, i, 0]
        assert fn(a) == getattr(sh, api)(b)
        scalar = np.empty((), dtype=object)
        scalar[()] = a
        assert np.isscalar(fn(scalar)) and fn(scalar) == fn(a)


def test_input_predicates_classify_views_without_converting_values():
    class Invalid:
        def __bool__(self):
            raise AssertionError("must not coerce unrelated values")

    feature = ns.Feature(ns.Point(1, 2))
    items = np.empty(4, dtype=object)
    items[:] = [feature, feature.geometry(), None, Invalid()]
    np.testing.assert_equal(ns.is_missing(items), [False, False, True, False])
    np.testing.assert_equal(ns.is_geometry(items), [True, True, False, False])
    np.testing.assert_equal(ns.is_valid_input(items), [True, True, True, False])
