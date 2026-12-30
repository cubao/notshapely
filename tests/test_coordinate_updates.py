import numpy as np
import pytest

import notshapely as ns


def collection():
    geom = ns.GeometryCollection(
        [
            ns.Point(1, 2),
            ns.LineString([[2, 3, 4], [4, 5, 6]]),
            ns.MultiPolygon([ns.box(0, 0, 1, 1)]),
            ns.Point(),
        ]
    )
    return ns.FeatureCollection(
        [
            ns.Feature(),
            ns.Feature(geom, {"name": "test"}).id("f"),
            ns.Feature(ns.Point(2, 1)),
        ]
    )


def test_frames():
    fc = collection()
    original = fc.as_numpy()
    assert ns.count_coordinates(fc) == len(original)
    np.testing.assert_array_equal(ns.get_coordinates(fc), original[:, :2])
    for t in [1, 3, -2]:
        xyz = original + [t, 2, 3]
        assert fc.set_coordinates(xyz) is fc
        np.testing.assert_array_equal(fc.as_numpy(), xyz)
        assert fc[0].geometry() is None
        assert fc[1].properties() == {"name": "test"} and fc[1].id() == "f"
        assert fc[1].geometry()[3].is_empty
        wire = fc.to_geobuf(precision=3, only_xy=True)
        decoded = ns.FeatureCollection().from_geobuf(wire)
        np.testing.assert_array_equal(ns.get_coordinates(decoded), xyz[:, :2])
    copy = ns.set_coordinates(fc, original[:, :2])
    assert isinstance(copy, ns.FeatureCollection)
    np.testing.assert_array_equal(copy.as_numpy()[:, 2], 0)
    np.testing.assert_array_equal(fc.as_numpy(), xyz)
    assert copy[1].properties() == fc[1].properties()
    assert not original.flags.writeable
    np.testing.assert_array_equal(original[0], [1, 2, 0])


@pytest.mark.parametrize("level", ["feature", "collection"])
def test_affine_and_callback(level):
    fc = collection()
    obj = {"geometry": fc[1].geometry(), "feature": fc[1], "collection": fc}[level]
    initial = obj.as_numpy()
    T = np.array([[0, -1, 0, 10], [1, 0, 0, 20], [0, 0, 2, 30], [0, 0, 0, 1]])
    expected = initial @ T[:3, :3].T + T[:3, 3]
    assert obj.affine(T) is obj
    np.testing.assert_array_equal(obj.as_numpy(), expected)
    assert obj.set_coordinates(initial).transform(T.tolist()) is obj
    np.testing.assert_array_equal(obj.as_numpy(), expected)
    seen = []

    def apply(pt):
        seen.append(pt)
        return (T[:3, :3] @ pt + T[:3, 3]).tolist()

    assert obj.set_coordinates(initial).transform(apply) is obj
    np.testing.assert_array_equal(seen, initial)
    np.testing.assert_array_equal(obj.as_numpy(), expected)


def test_xy_and_cache():
    feature = ns.Feature(ns.box(0, 0, 1, 1))
    ns.prepare(feature)
    old = feature.geometry()
    assert feature.contains(ns.Point(0.5, 0.5))
    feature.transform(lambda p: p + [10, 0, 0])
    assert not feature.has_z and not ns.is_prepared(feature)
    assert not old.contains(ns.Point(0.5, 0.5))
    assert not feature.contains(ns.Point(0.5, 0.5))
    assert feature.contains(ns.Point(10.5, 0.5))
    feature.transform(lambda p: p + [0, 0, 7])
    assert feature.has_z
    assert ns.set_coordinates(feature, old.as_numpy()).geometry().has_z
    assert not feature.set_coordinates(old.as_numpy()[:, :2]).has_z
    assert ns.Point().set_coordinates(np.empty((0, 3))).is_empty


def test_failures_are_atomic():
    fc = collection()
    original = fc.to_dict()
    for bad in [np.eye(3), np.ones((4, 4)), np.full((4, 4), np.inf)]:
        with pytest.raises(ValueError):
            fc.transform(bad)
    for bad in [np.zeros(3), fc.as_numpy()[:-1], np.full_like(fc.as_numpy(), np.nan)]:
        with pytest.raises(ValueError):
            fc.set_coordinates(bad)
    with pytest.raises(ValueError):
        fc.transform(lambda p: p[:2])

    def fail(p):
        if p[2] > 0:
            raise RuntimeError("bad point")
        return p + 1

    with pytest.raises(RuntimeError, match="bad point"):
        fc.transform(fail)
    assert fc.to_dict() == original


@pytest.mark.parametrize("fmt", ["json", "msgpack", "geobuf"])
def test_foreign_members(fmt):
    g = ns.GeometryCollection([ns.Point(1, 2)]).custom_properties(
        {"geometry": "label", "features": [1, 2], "bbox": [1, 2, 1, 2]}
    )
    f = (
        ns.Feature(g, {"name": "local"})
        .id(42)
        .custom_properties({"name": "extra", "features": {"x": None}})
    )
    fc = ns.FeatureCollection([f]).custom_properties({"geometry": True, "source": "a"})
    expected = fc.to_dict()
    fc.transform(lambda p: p + [2, 0, 0])
    expected["features"][0]["geometry"]["geometries"][0]["coordinates"] = [3, 2]
    wire = getattr(fc, "to_" + fmt)()
    out = getattr(ns.FeatureCollection(), "from_" + fmt)(wire)
    assert out.to_dict() == expected
    assert out[0].geometry().custom_properties() == g.custom_properties()
    assert out[0].custom_properties() == f.custom_properties()
    assert out.custom_properties() == fc.custom_properties()
    assert out[0].geometry().geom_type == "GeometryCollection"
    assert out.custom_properties({}) is out and out.custom_properties() == {}
    for obj, key in [(g, "geometries"), (f, "properties"), (fc, "features")]:
        with pytest.raises(ValueError):
            obj.custom_properties({key: 0})


@pytest.mark.parametrize("column", [0, 1])
@pytest.mark.parametrize(
    "wkt",
    [
        "LINEARRING (0 0, 4 0, 4 4, 0 0)",
        "POLYGON ((0 0, 5 0, 5 5, 0 5, 0 0), (1 1, 2 1, 2 2, 1 1))",
        "MULTIPOLYGON (((0 0, 1 0, 0 1, 0 0)), ((4 4, 5 4, 4 5, 4 4)))",
    ],
)
def test_unclosed_ring_rejected_before_mutation(wkt, column):
    geom = ns.from_wkt(wkt)
    feature = ns.Feature(ns.GeometryCollection([ns.Point(7, 8), geom]))
    ns.prepare(feature)
    original = feature.to_dict()
    coordinates = feature.as_numpy() + 2
    coordinates[-1, column] += 1
    with pytest.raises(ValueError, match="closed"):
        feature.set_coordinates(coordinates)
    assert ns.is_prepared(feature)
    assert feature.to_dict() == original

    batch = ns.empty(2)
    batch[0], batch[1] = ns.Point(7, 8), geom
    first = batch[0]
    with pytest.raises(ValueError, match="closed"):
        ns.set_coordinates(batch, coordinates)
    assert batch[0] is first and batch[1] is geom


def test_coordinate_closure_uses_xy_only():
    ring = ns.LinearRing([[1, 1], [1, 2], [2, 2], [1, 1]])
    data = ring.as_numpy().copy()
    data[-1, 2] = 5
    assert ring.set_coordinates(data).is_closed
    assert ring.coordinates()[-1] == [1, 1, 5]
    # A caller can still move an open GeoJSON ring without changing its size.
    poly = ns.from_geojson('{"type":"Polygon","coordinates":[[[0,0],[1,0],[0,1]]]}')
    assert len(poly.set_coordinates(poly.as_numpy() + 1).as_numpy()) == 3


def test_mixed_dimension_transform_keeps_xy_leaves():
    original = ns.Feature(ns.GeometryCollection([ns.Point(1, 2), ns.Point(3, 4, 5)]))
    for include_z in (True, None):
        out = ns.transform(original, lambda a: a + 1, include_z=include_z)
        assert out.geometry()[0].coordinates() == [2, 3]
        assert out.geometry()[1].coordinates() == [4, 5, 6]
        assert original.geometry()[0].coordinates() == [1, 2]
        assert not out.geometry()[0].has_z


def test_transform_feature_collection_retains_structure_and_metadata():
    fc = collection()
    original = fc.to_dict()
    out = ns.transform(fc, lambda coords: coords + 1, include_z=None)
    assert isinstance(out, ns.FeatureCollection)
    assert out[0].geometry() is None
    assert out[1].properties() == fc[1].properties() and out[1].id() == "f"
    assert out[1].geometry()[0].coordinates() == [2, 3]
    assert out[1].geometry()[1].coordinates() == [[3, 4, 5], [5, 6, 7]]
    assert out[2].geometry().coordinates() == [3, 2]
    assert fc.to_dict() == original


def test_snapshot_shapes_indexes_and_alignment():
    fc = collection()
    view = fc[1].geometry()
    snapshot = view.as_numpy()
    assert not snapshot.flags.writeable
    assert snapshot.shape == (8, 3)
    np.testing.assert_array_equal(view.as_numpy(), fc.as_numpy()[:-1])
    data = np.ndarray((9, 3), buffer=bytearray(217), dtype="float64", offset=1)
    data[:] = fc.as_numpy() + 10
    fc.set_coordinates(data)
    assert not np.shares_memory(data, fc.as_numpy())
    np.testing.assert_array_equal(fc.as_numpy(), data)
    for a in [data, data.astype(">f8"), np.asfortranarray(data)]:
        np.testing.assert_array_equal(ns.set_coordinates(fc, a).as_numpy(), a)

    coords, ids = ns.get_coordinates([None, view, ns.Point(), fc], True, True)
    assert ids.dtype == np.intp
    np.testing.assert_array_equal(ids, [1] * 8 + [3] * 9)
    assert np.isnan(coords[0, 2]) and coords[1, 2] == 4
    np.testing.assert_array_equal(coords[8:], data)
    for z in (False, True):
        empty, indices = ns.get_coordinates([None, ns.Point()], z, True)
        assert empty.shape == (0, 2 + z)
        assert indices.shape == (0,) and indices.dtype == np.intp


@pytest.mark.parametrize("indexed", [False, True])
def test_export_completes_before_numpy_can_replace_a_view(monkeypatch, indexed):
    source = ns.Feature(ns.LineString([[1, 2], [3, 4]]))
    items = ns.empty(1)
    items[0] = source.geometry()
    real_empty = np.empty

    def replace_during_allocation(shape, *args, **kwargs):
        data = real_empty(shape, *args, **kwargs)
        if shape == (2, 2):
            data.fill(-1)
            source.geometry(ns.Point(5, 6))
        return data

    with monkeypatch.context() as patch:
        patch.setattr(np, "empty", replace_during_allocation)
        result = ns.get_coordinates(items, return_index=indexed)

    if indexed:
        result, ids = result
        np.testing.assert_equal(ids, [0, 0])
        assert ids.flags.writeable and ids.dtype == np.intp
    np.testing.assert_equal(result, [[1, 2], [3, 4]])
    result.fill(0)
    np.testing.assert_equal(source.as_numpy()[:, :2], [[1, 2], [3, 4]])
