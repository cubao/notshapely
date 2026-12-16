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
