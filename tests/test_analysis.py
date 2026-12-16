import numpy as np
import pytest
import shapely as sh
from shapely.geometry import shape
import notshapely as ns

shapes = [
    ns.Point(0, 0),
    ns.Point(0.5, 0.5),
    ns.LineString([(-1, 0.5), (2, 0.5)]),
    ns.LineString([(0, 0), (1, 1)]),
    ns.box(0, 0, 1, 1),
    ns.box(1, 0, 2, 1),
    ns.Point(),
]


@pytest.mark.parametrize("a", shapes)
@pytest.mark.parametrize("b", shapes)
def test_relation(a, b):
    f = ns.Feature(a)
    for k in [
        "relate",
        "touches",
        "overlaps",
        "crosses",
        "contains_properly",
        "equals_identical",
    ]:
        assert getattr(ns, k)(f, b) == getattr(sh, k)(shape(a), shape(b)), k
    assert ns.relate_pattern(f, b, "T********") == sh.relate_pattern(
        shape(a), shape(b), "T********"
    )
    assert ns.dwithin(a, b, 0.5) == sh.dwithin(shape(a), shape(b), 0.5)


@pytest.mark.parametrize("a", shapes)
@pytest.mark.parametrize("d", [-0.1, 0.25])
def test_buffer(a, d):
    result = ns.buffer(ns.Feature(a), d)
    oracle = sh.buffer(shape(a), d)
    assert result.area == pytest.approx(oracle.area, abs=1e-6)
    assert a.buffer(d).area == pytest.approx(shape(a).buffer(d).area, abs=1e-6)


def test_linear():
    line = ns.LineString([(0, 0, 0), (3, 4, 5), (9, 4, 8)])
    p = ns.Point(4, 6)
    for d in [-100, -0.35, 0, 0.2, 1, 4, 100]:
        for norm in [True, False]:
            expected = shape(line).interpolate(d, normalized=norm)
            np.testing.assert_allclose(
                line.interpolate(d, norm).as_numpy(), expected.coords
            )
            assert ns.line_locate_point(ns.Feature(line), p, norm) == pytest.approx(
                shape(line).project(shape(p), normalized=norm)
            )
    assert line.segmentize(1).length == pytest.approx(line.length)
    assert ns.get_num_points(line.segmentize(1)) == 12
    assert line.simplify(5).coordinates() == [[0, 0, 0], [9, 4, 8]]
    other = ns.LineString([(0, 0), (1, 2), (2, 2)])
    for k in ["hausdorff_distance", "frechet_distance"]:
        assert getattr(ns, k)(line, other) == pytest.approx(
            getattr(sh, k)(shape(line), shape(other))
        )
    assert ns.remove_repeated_points(
        ns.LineString([(0, 0), (0, 0), (1, 2)])
    ).coordinates() == [[0, 0], [1, 2]]


def test_surface():
    p = ns.box(0, 0, 4, 4).difference(ns.box(1, 1, 3, 3))
    assert p.contains(p.representative_point())
    assert not ns.contains_xy(p, 0, 1)
    assert ns.intersects_xy(p, 0, 1)


@pytest.mark.parametrize("cap", ["round", "flat", "square"])
@pytest.mark.parametrize("join", ["round", "mitre", "bevel"])
def test_buffer_styles(cap, join):
    g = ns.LineString([(0, 0), (3, 0), (3, 4)])
    a = ns.buffer(g, 0.5, cap_style=cap, join_style=join)
    b = sh.buffer(shape(g), 0.5, cap_style=cap, join_style=join)
    assert a.area == pytest.approx(b.area, abs=1e-6)
    assert g.buffer(
        0.5,
        quad_segs=8,
        cap_style=ns.BufferCapStyle[cap],
        join_style=ns.BufferJoinStyle[join],
    ).area == pytest.approx(b.area, abs=1e-6)


def test_broadcast_buffer():
    line = ns.LineString([(0, 0), (2, 0)])
    out = ns.buffer(line, [1.0, -1.0], single_sided=True)
    assert out[0].bounds == (0, 0, 2, 1)
    assert out[1].bounds == (0, -1, 2, 0)
    assert ns.buffer(ns.Point(0, 0), 1, cap_style="square").area == 4
    assert ns.buffer(ns.Point(0, 0), 1, cap_style="flat").is_empty
