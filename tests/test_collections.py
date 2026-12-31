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


@pytest.mark.parametrize("name", ["linestrings", "linearrings"])
def test_numpy_lines(name):
    make = getattr(ns, name)
    expected = getattr(sh, name)
    data = np.arange(144).reshape(2, 3, 8, 3)
    unaligned = np.ndarray((2, 8, 3), dtype="float64", buffer=bytearray(385), offset=1)
    unaligned[:] = data[:, 0]
    for a in [
        unaligned,
        data,
        data[0, 0],
        data[:, ::-1, ::-2, :2],
        data.astype(">f8"),
        data.astype("float32"),
        data[:0],
        data[:, :0],
        data[:, :, :0],
        data[0, 0, :0],
    ]:
        a.setflags(write=False)
        out = make(a)
        if (
            name == "linearrings"
            and not a.shape[-2]
            and sh.__version__.startswith("2.0.")
        ):
            # Shapely 2.0 on Python 3.9 rejects zero rows in its array
            # constructor but supports the same empty ring through WKT.
            ref = sh.from_wkt(np.full(a.shape[:-2], "LINEARRING EMPTY"))
        else:
            ref = expected(a)
        if a.ndim == 2:
            assert isinstance(out, ns.Geometry)
            assert out.geom_type == ref.geom_type
        else:
            assert out.shape == ref.shape == a.shape[:-2]
            assert out.dtype == object
        np.testing.assert_array_equal(
            ns.get_coordinates(out, include_z=True),
            sh.get_coordinates(ref, include_z=True),
        )
    coords = np.array([[0, 0, 1], [3, 0, 2], [3, 4, 3], [0, 0, 4]], dtype=float)
    batch = make(np.stack([coords, coords]))
    assert batch[0].to_json() == make(coords.tolist()).to_json()
    batch[0].coordinates([])
    assert batch[0].is_empty and batch[1].length == 12
    snapshot = make(coords)
    coords[:] = -5
    assert snapshot.length == 12
    np.testing.assert_equal(make([0, 1, 2], [1, 0, 2], 4).coords[1], (1, 0, 4))
    for invalid in [
        np.zeros((2, 4, 4)),
        np.ones((3, 2, 1)),
        np.broadcast_to([0, np.nan], (2, 5, 2)),
        np.broadcast_to([0, 1, np.inf], (2, 5, 3)),
        np.ma.array(coords, mask=(coords == -5)),
    ]:
        with pytest.raises(ValueError):
            make(invalid)


@pytest.mark.parametrize("name", ["linestrings", "linearrings"])
@pytest.mark.parametrize("dim", [2, 3])
def test_numpy_lines_reject_nonfinite_tail(name, dim):
    make = getattr(ns, name)
    for length in [2, 257]:
        coords = np.ones((3, length, dim))
        for value in [np.inf, -np.inf, np.nan]:
            coords[-1, -1, -1] = value
            with pytest.raises(ValueError, match="Non-finite"):
                make(coords)


@pytest.mark.parametrize(
    "ctor", [ns.LineString, ns.LinearRing, ns.MultiPoint, ns.Polygon]
)
@pytest.mark.parametrize("dim", [2, 3])
def test_native_array_constructors(ctor, dim):
    coords = np.array([[0, 0, 1], [3, 0, 2], [3, 4, 3], [0, 0, 4]])[:, :dim]
    raw = bytearray(1 + coords.size * 8)
    unaligned = np.ndarray(coords.shape, dtype="float64", buffer=raw, offset=1)
    unaligned[:] = coords
    for a in (
        coords,
        unaligned,
        coords[::-1],
        coords.astype(">f8"),
        coords.astype("f"),
        coords[:0],
    ):
        a.setflags(write=False)
        expected = ctor(a.tolist())
        geom = ctor(a)
        assert geom.to_json() == expected.to_json()
        assert geom.has_z == expected.has_z
        assert geom.to_msgpack() == expected.to_msgpack()
        assert geom.custom_properties() == {}
        feature = ns.Feature(geom, {"label": "route"}).id(7)
        assert feature.geometry().to_json() == expected.to_json()
    a = coords.copy()
    g = ctor(a)
    before = g.to_json()
    a[:] = 0
    assert g.to_json() == before
    for bad in [np.zeros((5, 4)), np.array([[np.inf, 0]]), np.array([[0, np.nan]])]:
        with pytest.raises(ValueError):
            ctor(bad)


@pytest.mark.parametrize("make", [ns.Polygon, ns.polygons])
def test_polygon_from_array_with_holes(make):
    shell = np.array([[0, 0], [8, 0], [8, 8], [0, 8]])
    h = np.array([[1, 1], [1, 3], [3, 2]])
    rings = [h, h + 3]
    expected = ns.Polygon(shell.tolist(), [r.tolist() for r in rings])
    for holes in [rings, np.stack(rings), [h, (h + 3).tolist()], iter(rings)]:
        actual = make(shell, holes=holes)
        assert actual.to_dict() == expected.to_dict()
        assert actual.area == 60
    with pytest.raises(ValueError):
        make(shell, holes=[np.array([[1, 1], [2, np.nan], [3, 3]])])


@pytest.mark.parametrize(
    "make,ctor", [(ns.polygons, ns.Polygon), (ns.multipoints, ns.MultiPoint)]
)
def test_sequence_factories(make, ctor):
    a = np.arange(2 * 3 * 4 * 3).reshape((2, 3, 4, 3))
    for v in (a, a[::-1, :, :, :2], a[:0], a[:, :, :0]):
        out = make(v)
        assert out.dtype == object and out.shape == v.shape[:-2]
        for i in np.ndindex(out.shape):
            assert out[i].to_dict() == ctor(v[i].tolist()).to_dict()


@pytest.mark.parametrize("include_z", [False, True])
def test_indexed_coordinates_and_strided_assignment(include_z):
    wkt = np.array(
        [
            ["POINT EMPTY", "POINT (1 -2)", "POINT Z (3 4 5)"],
            [None, "MULTIPOINT ((1 -2), (3 4))", "LINESTRING Z (1 1 1, 2 2 2)"],
            [
                "GEOMETRYCOLLECTION (POINT (3 4), LINESTRING Z (1 1 1, 2 2 2))",
                "MULTILINESTRING ((0 0, 3 4), (1 1, 2 2))",
                "POLYGON ((0 0, 5 0, 5 5, 0 5, 0 0), (1 1, 2 1, 2 2, 1 1))",
            ],
        ],
        dtype=object,
    )
    actual, expected = ns.from_wkt(wkt).T, sh.from_wkt(wkt).T
    opts = dict(include_z=include_z, return_index=True)
    coords, ids = ns.get_coordinates(actual, **opts)
    ref_coords, ref_ids = sh.get_coordinates(expected, **opts)
    np.testing.assert_array_equal(ids, ref_ids)
    np.testing.assert_array_equal(coords, ref_coords)
    assert ns.set_coordinates(actual, coords + 1) is actual
    sh.set_coordinates(expected, ref_coords + 1)
    for geom, ref in zip(actual.flat, expected.flat):
        assert (geom is None) == (ref is None)
        if geom is not None:
            assert geom.geom_type == ref.geom_type
            np.testing.assert_array_equal(
                ns.get_coordinates(geom, include_z=True),
                sh.get_coordinates(ref, include_z=True),
            )
