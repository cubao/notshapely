"""Exercise Shapely's own parameter tables and array assertions with both backends."""

from functools import partial
from pathlib import Path
import runpy
import numpy as np
import pytest
import shapely as sh
import notshapely as ns


upstream = runpy.run_path(
    str(
        Path(__file__).resolve().parents[1]
        / "reference/shapely/tests/test_predicates.py"
    )
)


def wkts(suffix):
    for geom in upstream["all_types" + suffix]:
        # A Mapbox multipoint/line/polygon cannot hold an EMPTY component.
        if geom.geom_type.startswith("Multi") and any(g.is_empty for g in geom.geoms):
            continue
        yield sh.to_wkt(geom, rounding_precision=-1)


def differential(func):
    kwargs = {}
    if isinstance(func, partial):
        kwargs = func.keywords
        func = func.func

    def compare(*args):
        def convert(lib, a):
            if isinstance(a, list):
                return [convert(lib, v) for v in a]
            return lib.from_wkt(a.wkt)

        expected = func(*(convert(sh, a) for a in args), **kwargs)
        actual = getattr(ns, func.__name__)(*(convert(ns, a) for a in args), **kwargs)
        np.testing.assert_array_equal(actual, expected)
        return actual

    return compare


@pytest.mark.parametrize("func", upstream["UNARY_PREDICATES"])
@pytest.mark.parametrize("text", [*wkts(""), *wkts("_z")])
def test_unary(text, func):
    upstream["test_unary_array"](sh.from_wkt(text), differential(func))


@pytest.mark.parametrize("func", upstream["BINARY_PREDICATES"])
@pytest.mark.parametrize("text", list(wkts("")))
def test_binary(text, func):
    upstream["test_binary_array"](sh.from_wkt(text), differential(func))


@pytest.mark.parametrize("api", ["dwithin", "equals_exact"])
def test_threshold_broadcast(api):
    def evaluate(lib):
        a = lib.from_wkt("POINT (0 0)")
        b = lib.from_wkt("POINT (1 0)")
        return getattr(lib, api)([a, b, None], a, [[0.5], [1.0]])

    np.testing.assert_array_equal(evaluate(ns), evaluate(sh))


@pytest.mark.parametrize("text", list(wkts("")))
@pytest.mark.parametrize("name", ["difference", "intersection", "union"])
def test_set_operation_array(text, name):
    def evaluate(lib):
        a = lib.from_wkt(text)
        b = lib.from_wkt("POINT (2 3)")
        return getattr(lib, name)([a, a], b)

    expected = evaluate(sh)
    actual = evaluate(ns)
    assert actual.shape == expected.shape
    for a, b in zip(actual, expected):
        assert a.geom_type == b.geom_type
        assert sh.from_wkt(a.wkt).equals(b)


@pytest.mark.parametrize(
    "a",
    [
        "POINT EMPTY",
        "LINESTRING EMPTY",
        "POLYGON EMPTY",
        "MULTIPOINT EMPTY",
        "MULTIPOLYGON EMPTY",
        "MULTILINESTRING EMPTY",
        "GEOMETRYCOLLECTION EMPTY",
        "GEOMETRYCOLLECTION (LINESTRING EMPTY)",
    ],
)
@pytest.mark.parametrize(
    "b", ["POINT (0 0)", "LINESTRING (0 0,1 1)", "POLYGON ((0 0,0 1,1 1,0 0))"]
)
def test_empty_overlay(a, b):
    for name in ("intersection", "difference"):

        def evaluate(lib):
            return getattr(lib, name)(lib.from_wkt(a), lib.from_wkt(b)).wkt

        assert evaluate(ns) == evaluate(sh)
