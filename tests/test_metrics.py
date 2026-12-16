import notshapely as ns
import shapely as sh
import pytest
import numpy as np
from shapely.geometry import shape


@pytest.mark.parametrize(
    "g",
    [
        ns.Point(2, 3),
        ns.Point(),
        ns.LineString([(0, 0), (2, 2)]),
        ns.box(0, 0, 4, 2),
        ns.MultiPoint([[1, 3], [1, 2], [5, 7], [2, 0]]),
        ns.Polygon([(3, 1), (4, 2), (2, 4), (1, 3)]),
    ],
)
def test_metrics(g):
    ref = shape(g)
    f = ns.Feature(g)
    for k in ("minimum_bounding_radius", "minimum_clearance"):
        assert getattr(ns, k)(f) == pytest.approx(getattr(sh, k)(ref))
    for k in (
        "minimum_bounding_circle",
        "minimum_rotated_rectangle",
        "minimum_clearance_line",
        "minimum_width",
    ):
        out = getattr(ns, k)(f)
        expected = getattr(sh, k)(ref)
        assert out.area == pytest.approx(expected.area, abs=1e-6)
        assert out.length == pytest.approx(expected.length, abs=1e-6)
    assert ns.is_valid_reason(f) == "Valid Geometry"
    other = ns.Point(-1, 0)
    line = ns.shortest_line(f, other)
    if g.is_empty:
        assert line is None
    else:
        assert line.length == pytest.approx(sh.distance(ref, shape(other)))


def test_random_hulls():
    rng = np.random.default_rng(42)
    for size in (3, 6, 12, 50, 100):
        pts = ns.MultiPoint(rng.normal(size=(size, 2)))
        ref = shape(pts)
        assert ns.minimum_bounding_radius(pts) == pytest.approx(
            sh.minimum_bounding_radius(ref)
        )
        assert ns.oriented_envelope(pts).area == pytest.approx(
            sh.oriented_envelope(ref).area
        )


@pytest.mark.parametrize("directed", [True, False])
def test_merge(directed):
    g = ns.MultiLineString([[[0, 0], [1, 0]], [[2, 0], [1, 0]], [[2, 0], [3, 0]]])
    out = ns.line_merge(ns.Feature(g), directed=directed)
    expected = sh.line_merge(shape(g), directed=directed)
    assert shape(out).equals(expected)
    assert ns.get_num_geometries(out) == sh.get_num_geometries(expected)
