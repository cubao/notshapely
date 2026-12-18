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


@pytest.mark.parametrize("level", ["geometry", "feature", "collection"])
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
    assert old.contains(ns.Point(0.5, 0.5))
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
