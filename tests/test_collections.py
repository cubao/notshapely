import numpy as np
import pytest
import shapely as sh

import notshapely as ns


def test_factories():
    pts = ns.points([0, 1], [1, 2], 3)
    np.testing.assert_array_equal(ns.get_coordinates(pts, True), [[0, 1, 3], [1, 2, 3]])
    assert ns.multipoints(pts).geom_type == "MultiPoint"
    coords = [[0, 0], [1, 0], [1, 1]]
    rings = ns.linearrings([coords, coords])
    assert rings.shape == (2,) and rings[0].is_closed
    assert ns.polygons(rings)[0].area == 0.5
    assert ns.polygons(coords).area == 0.5
    assert ns.linestrings(coords).length == 2
    assert ns.multilinestrings([ns.linestrings(coords)]).length == 2
    assert ns.multipolygons([ns.box(0, 0, 1, 1)]).area == 1
    assert ns.geometrycollections([pts[0], pts[1]]).geom_type == "GeometryCollection"


def test_arrays():
    a = ns.box(0, 0, 2, 2)
    b = ns.box(1, 1, 3, 3)
    assert ns.union_all([ns.Feature(a), None, b]).area == 7
    assert ns.unary_union([a, b]).area == 7
    assert ns.intersection_all([a, b]).area == 1
    assert ns.symmetric_difference_all([a, b]).area == 6
    np.testing.assert_equal(
        ns.area(ns.union_all([[a, b], [a, None]], axis=1)), [7.0, 4.0]
    )
    assert ns.union_all([]).is_empty
    np.testing.assert_equal(ns.total_bounds([None, a, b]), [0.0, 0.0, 3.0, 3.0])
    assert ns.clip_by_rect(a, 1, 1, 3, 3).area == 1
    np.testing.assert_equal(ns.is_missing([None, a]), [True, False])
    np.testing.assert_equal(ns.is_valid_input([None, a, 1]), [True, True, False])
    np.testing.assert_equal(ns.is_geometry([None, a]), [False, True])


def test_coords():
    p = ns.Point(1, 2)
    v = ns.MultiPoint([[2, 3, 4], [5, 6, 7]])
    a = [ns.Feature(p), None, v]
    coords, idx = ns.get_coordinates(a, True, True)
    np.testing.assert_equal(coords, [[1, 2, np.nan], [2, 3, 4], [5, 6, 7]])
    np.testing.assert_equal(idx, [0, 2, 2])
    assert ns.count_coordinates(a) == 3
    parts, index = ns.get_parts(a, return_index=True)
    np.testing.assert_equal(index, idx)
    assert parts[1].z == 4
    assert ns.set_coordinates(p, [[3, 4]]).x == 3 and p.x == 1
    result = ns.set_coordinates(parts, coords[:, :2] + 1)
    assert result is parts
    assert parts[0].x == 2
    assert len(ns.get_rings([ns.box(0, 0, 1, 1)])) == 1
    assert len(ns.get_segments(ns.LineString([[0, 0], [1, 2], [3, 4]]))) == 2


def test_prepare():
    f = ns.Feature(ns.box(0, 0, 1, 1))
    assert not ns.is_prepared(f)
    ns.prepare(f)
    assert ns.is_prepared(f.geometry())
    f.properties({"x": 1})
    assert ns.is_prepared(f)
    ns.destroy_prepared(f)
    assert not ns.is_prepared(f)
    ns.prepare(f)
    f.geometry(ns.Point(1, 2))
    assert not ns.is_prepared(f)


def test_numpy_points():
    base = np.arange(60).reshape(2, 10, 3)
    unaligned = np.ndarray((2, 3), dtype="float64", buffer=bytearray(49), offset=1)
    unaligned[:] = [[1, 2, 3], [4, 5, 6]]
    for a in [
        unaligned,
        base,
        base[:, ::-2, :2],
        base.astype(">f8"),
        base.astype("float32"),
        base[:, :0],
        base[:0],
    ]:
        a.setflags(write=False)
        points = ns.points(a)
        assert points.dtype == object and points.shape == a.shape[:-1]
        np.testing.assert_array_equal(
            ns.get_coordinates(points, include_z=True),
            sh.get_coordinates(sh.points(a), include_z=True),
        )
    xy = np.array([[1.0, 2.0], [3.0, 4.0]])
    p = ns.points(xy)
    xy[:] = -1
    np.testing.assert_array_equal(ns.get_coordinates(p), [[1, 2], [3, 4]])
    assert all(p.is_empty for p in ns.points(np.empty((2, 0))))
    masked = np.ma.array(xy, mask=[[True, False], [False, False]])
    with pytest.raises(ValueError):
        ns.points(masked)
    for invalid in [
        np.zeros((2, 4)),
        np.array([[0, np.nan]]),
        np.array([[0, 1, np.inf]]),
    ]:
        with pytest.raises(ValueError):
            ns.points(invalid)


def test_generated_fields_and_snapshots():
    point = ns.points(np.array([[2.0, 3.0]]))[0]
    tree = ns.STRtree([point])
    assert point.to_json() == ns.Point(2.0, 3.0).to_json()
    assert point.custom_properties() == {}
    assert ns.Point().from_geobuf(point.to_geobuf()).to_dict() == point.to_dict()
    point.custom_properties({"b": 1, "a": 2}).coordinates([7, 8])
    assert list(point.to_dict()) == ["type", "coordinates", "b", "a"]
    assert point.coordinates() == [7, 8]
    assert tree.geometries[0].to_dict() == ns.Point(2, 3).to_dict()
    assert tree.geometries[0].coordinates([0, 0]).to_dict() == ns.Point(0, 0).to_dict()
    for g in [point, ns.box(0, 0, 1, 1), ns.Point().centroid, ns.Feature(point)]:
        for fmt in ["json", "msgpack", "geobuf"]:
            payload = getattr(g, "to_" + fmt)()
            decoded = getattr(ns.GeoJSON(), "from_" + fmt)(payload)
            assert decoded.to_dict() == g.to_dict()
    # Parsed GeoJSON keeps its own ordering, even with nonstandard member order.
    obj = ns.from_geojson('{"coordinates":[1,2],"name":"foo","type":"Point"}')
    assert list(obj.coordinates([0, 1]).to_dict()) == ["coordinates", "name", "type"]
