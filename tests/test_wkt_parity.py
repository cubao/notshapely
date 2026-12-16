"""Differential tests using WKT literals from the vendored Shapely suite."""

import ast
import re
from pathlib import Path
import numpy as np
import pytest
import shapely as sh
import notshapely as ns


def corpus():
    root = Path(__file__).resolve().parents[1] / "reference/shapely/tests"
    literals = set()
    for path in root.rglob("*.py"):
        for node in ast.walk(ast.parse(path.read_text(encoding="utf8"))):
            if isinstance(node, ast.Constant) and isinstance(node.value, str):
                text = node.value.strip()
                if re.match(
                    r"^(?:MULTI)?(?:POINT|LINESTRING|POLYGON|GEOMETRYCOLLECTION|LINEARRING)\s*(?:Z\s*)?(?:\(|EMPTY)",
                    text,
                    re.I,
                ):
                    literals.add(text)
    for text in sorted(literals):
        if re.search(r"\b(?:M|ZM|NAN|INF|INFINITY)\b|\(\s*EMPTY|,\s*EMPTY", text, re.I):
            continue
        g = sh.from_wkt(text, on_invalid="ignore")
        if g is not None and not sh.has_m(g):
            yield text


WKTS = list(corpus())
UNARY = """area length bounds get_dimensions get_coordinate_dimension get_num_geometries get_num_points get_num_interior_rings get_num_coordinates get_x get_y get_z get_m get_type_id has_z has_m is_empty is_geometry is_valid_input is_missing is_closed is_ccw is_ring is_simple is_valid get_srid get_precision count_coordinates total_bounds""".split()


@pytest.mark.parametrize("api", UNARY)
@pytest.mark.parametrize("text", WKTS)
def test_wkt_metadata(api, text):
    a, b = ns.from_wkt(text), sh.from_wkt(text)
    if (
        b.is_empty
        and b.geom_type == "Point"
        and api in ("get_x", "get_y", "get_z", "get_m")
    ):
        with pytest.raises(sh.errors.GEOSException, match="empty Point"):
            getattr(sh, api)(b)
        with pytest.raises(ValueError, match="empty Point"):
            getattr(ns, api)(a)
        return
    np.testing.assert_allclose(
        getattr(ns, api)(a), getattr(sh, api)(b), atol=1e-12, err_msg=text
    )


def test_reference_cases_present():
    assert len(WKTS) >= 167


POINT = "POINT (1 1)"
LINE = "LINESTRING (-1 1, 3 1)"
BOX = "POLYGON ((0 0, 2 0, 2 2, 0 2, 0 0))"
OTHER = "POLYGON ((1 0, 3 0, 3 2, 1 2, 1 0))"
PAIRS = [
    (POINT, BOX),
    (BOX, POINT),
    (BOX, OTHER),
    (BOX, BOX),
    (LINE, BOX),
    (LINE, "LINESTRING (1 0, 1 2)"),
    (POINT, "POINT (3 3)"),
    (BOX, "POINT (0 1)"),
]
BINARY = """contains contains_properly covered_by covers crosses disjoint distance equals equals_identical intersects overlaps relate touches within intersection union difference symmetric_difference""".split()


def compare(actual, expected):
    if isinstance(expected, sh.Geometry):
        result = sh.from_wkt(ns.to_wkt(actual, rounding_precision=-1))
        assert result.geom_type == expected.geom_type
        assert result.equals(expected) or sh.equals_exact(
            result, expected, 1e-9, normalize=True
        )
    elif isinstance(expected, float):
        assert actual == pytest.approx(expected)
    else:
        assert actual == expected


@pytest.mark.parametrize("api", BINARY)
@pytest.mark.parametrize("a,b", PAIRS)
def test_wkt_pair(api, a, b):
    expected = getattr(sh, api)(sh.from_wkt(a), sh.from_wkt(b))
    x, y = ns.from_wkt(a), ns.from_wkt(b)
    compare(getattr(ns, api)(x, y), expected)
    compare(getattr(ns, api)(ns.Feature(x), ns.Feature(y)), expected)


@pytest.mark.parametrize(
    "api",
    "boundary centroid convex_hull envelope reverse force_2d force_3d extract_unique_points normalize minimum_bounding_radius minimum_clearance oriented_envelope minimum_rotated_rectangle point_on_surface".split(),
)
@pytest.mark.parametrize("text", [POINT, BOX, LINE, "MULTIPOINT ((0 0), (1 1), (0 1))"])
def test_wkt_operation(api, text):
    compare(getattr(ns, api)(ns.from_wkt(text)), getattr(sh, api)(sh.from_wkt(text)))
