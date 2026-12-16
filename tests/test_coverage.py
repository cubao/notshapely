import inspect
import math
import pytest
import shapely as sh
from shapely.geometry import shape
import notshapely as ns


def test_api_inventory():
    functions = {
        k
        for k in dir(sh)
        if not k.startswith("_") and inspect.isfunction(getattr(sh, k))
    }
    assert not {k for k in functions if not callable(getattr(ns, k, None))}


@pytest.mark.parametrize(
    "items,gap",
    [
        ([ns.box(0, 0, 1, 1), ns.box(1, 0, 2, 1)], 0),
        ([ns.box(0, 0, 1, 1), ns.box(0.9, 0, 2, 1)], 0),
        ([ns.box(0, 0, 1, 2), ns.box(1, 0, 2, 1)], 0),
        ([ns.box(0, 0, 1, 1), ns.box(1.1, 0, 2, 1)], 0.2),
    ],
)
def test_coverage(items, gap):
    oracle = [shape(g) for g in items]
    assert ns.coverage_is_valid(items, gap) == sh.coverage_is_valid(oracle, gap)
    bad = ns.coverage_invalid_edges(items, gap)
    expected = sh.coverage_invalid_edges(oracle, gap)
    for a, b in zip(bad, expected):
        assert a.is_empty == b.is_empty
    clean = ns.coverage_clean(items)
    assert ns.coverage_is_valid(clean)
    assert sum(g.area for g in clean) == pytest.approx(sh.union_all(oracle).area)


def test_simplify():
    left = ns.Polygon([(0, 0), (1, 0), (1.01, 0.5), (1, 1), (0, 1)])
    right = ns.Polygon([(1, 0), (2, 0), (2, 1), (1, 1), (1.01, 0.5)])
    cleaned = ns.coverage_simplify([left, right], 0.2, simplify_boundary=False)
    assert ns.coverage_is_valid(cleaned)
    assert ns.count_coordinates(cleaned) == 10
    assert sum(ns.area(cleaned)) == 2


@pytest.mark.parametrize("d", [-0.2, 0.2])
@pytest.mark.parametrize("style", ["round", "bevel", "mitre"])
def test_offset(d, style):
    line = ns.LineString([(0, 0), (1, 0), (1, 1)])
    out = ns.offset_curve(ns.Feature(line), d, join_style=style)
    assert (
        shape(out).hausdorff_distance(sh.offset_curve(shape(line), d, join_style=style))
        < 1e-9
    )


def test_options():
    p = ns.Point(1, 2, 3)
    assert not p.has_m and math.isnan(ns.get_m(p))
    with pytest.raises(ValueError):
        ns.setup_signal_checks(0)
    ns.setup_signal_checks()
