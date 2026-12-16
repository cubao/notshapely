import notshapely as ns
import shapely as sh
import pytest
from shapely.geometry import shape


def test_precision():
    a = ns.LineString([[0, 0], [0.1, 0.1], [0.9, 0.9]])
    assert ns.set_precision(a, 1).coordinates() == [[0, 0], [1, 1]]
    assert ns.get_precision(a) == 0
    assert ns.get_precision(ns.set_precision(ns.Feature(a), 0.1)) == 0.1
    assert ns.set_precision(a, 1, "pointwise").coordinates() == [[0, 0], [0, 0], [1, 1]]
    collapsed = ns.LineString([[0, 0], [0.1, 0.1]])
    assert ns.set_precision(collapsed, 1).is_empty
    assert ns.set_precision(collapsed, 1, "keep_collapsed").coordinates() == [
        [0, 0],
        [0, 0],
    ]


@pytest.mark.parametrize(
    "a",
    [
        ns.box(0, 0, 1, 2),
        ns.MultiPoint([[3, 3], [1, 2], [1, 3]]),
        ns.LineString([(3, 0), (1, 1), (0, 0)]),
    ],
)
def test_normalize(a):
    assert ns.normalize(a).wkt == sh.normalize(shape(a)).wkt
    assert ns.normalize(ns.Feature(a)).equals(a)


def test_snap():
    a = ns.LineString([(0, 0), (1, 0)])
    b = ns.MultiPoint([[0.01, 0], [0.5, 0.05]])
    assert ns.snap(a, b, 0.1).coordinates() == [[0.01, 0], [0.5, 0.05], [1, 0]]


@pytest.mark.parametrize(
    "p",
    [
        ns.box(0, 0, 2, 2),
        ns.box(0, 0, 8, 3),
        ns.box(0, 0, 6, 6).difference(ns.box(1, 1, 5, 5)),
    ],
)
def test_inscribed(p):
    radius = ns.maximum_inscribed_circle(ns.Feature(p), tolerance=0.001)
    assert p.contains(ns.get_point(radius, 0))
    assert radius.length == pytest.approx(
        sh.maximum_inscribed_circle(shape(p), tolerance=0.001).length, abs=0.002
    )
