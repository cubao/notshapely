import notshapely as ns
import shapely as sh
from shapely.geometry import shape
import pytest


def test_cross():
    a = ns.LineString([(0, 0), (2, 2), (2, 0), (0, 2)])
    assert ns.get_num_geometries(ns.node(a)) == 3
    assert shape(ns.node(a)).equals(sh.node(shape(a)))
    bow = ns.Polygon([(0, 0), (2, 2), (2, 0), (0, 2)])
    assert not bow.is_valid
    repaired = ns.make_valid(ns.Feature(bow))
    assert repaired.is_valid
    assert shape(repaired).equals(sh.make_valid(shape(bow)))


def test_faces():
    a = ns.box(0, 0, 4, 4)
    b = ns.box(1, 1, 2, 2)
    lines = [a.boundary, b.boundary, ns.LineString([(0, 0), (-1, -1)])]
    faces, cuts, dangles, invalid = ns.polygonize_full(lines)
    assert sorted(p.area for p in faces.geoms) == [1, 15]
    assert cuts.is_empty and invalid.is_empty
    assert len(dangles.geoms) == 1
    assert ns.build_area(ns.GeometryCollection(lines)).area == 15
    assert ns.polygonize(lines).area == 16


def test_splits():
    line = ns.LineString([(0, 0), (4, 0)])
    assert [g.length for g in ns.split(line, ns.Point(1, 0)).geoms] == [1, 3]
    cutter = ns.LineString([(1, -1), (1, 5)])
    assert len(ns.split(line, cutter).geoms) == 2
    with pytest.raises(ValueError):
        ns.split(line, line)
    parts = ns.split(ns.Feature(ns.box(0, 0, 4, 3)), cutter)
    assert sorted(g.area for g in parts.geoms) == [3, 9]
    forward, back = ns.shared_paths(line, ns.LineString([(3, 0), (1, 0)])).geoms
    assert forward.is_empty and back.length == 2
