import numpy as np
import pytest

import notshapely as n

ring = [[0, 0], [0, 1], [1, 0], [0, 0]]


@pytest.mark.parametrize(
    "g",
    [
        n.Point(1, 2, 3),
        n.MultiPoint(ring),
        n.LineString(ring),
        n.MultiLineString([ring, ring]),
        n.Polygon([ring]),
        n.MultiPolygon([[ring], [ring]]),
        n.GeometryCollection([n.Point(1, 2), n.Polygon([ring])]),
        n.FeatureCollection(),
        n.Feature(),
    ],
)
def test_roundtrip(g, tmp_path):
    for ext in ["json", "mpk", "pbf"]:
        path = tmp_path / f"data.{ext}"
        assert g.dump(path) is g
        assert n.GeoJSON().load(path).to_dict() == g.to_dict()


def test_native():
    f = n.Feature()
    props = {"z": None, "b": True, "a": [1, {"文本": False}], "i": 2**60, "j": -7}
    assert f.geometry(n.Point(1, 2, 3)).properties(props).id(5) is f
    f.custom_properties({"source": {"name": "survey"}})
    assert f.custom_properties("source") == {"name": "survey"}
    assert f.custom_properties("missing") is None
    assert f.custom_properties(["source", "missing"]) == [
        {"name": "survey"},
        None,
    ]
    for fmt in ["msgpack", "geobuf", "json"]:
        b = getattr(f, "to_" + fmt)()
        out = n.Feature()
        assert getattr(out, "from_" + fmt)(b) is out
        assert out.to_dict() == f.to_dict()
        assert list(out.properties()) == list(props)
        assert out.properties("a") == [1, {"文本": False}]
        assert out.properties("missing") is None
        assert out.properties(["missing", "z"]) == [None, None]
    assert n.Feature.__module__ == "notshapely._core"
    assert not hasattr(f, "get")


def test_property_setters_and_live_raw_views():
    f = n.Feature(n.Point(1, 2), {"name": "old"})
    assert f.properties("name") == "old"
    assert f.properties(["name", "missing"]) == ["old", None]
    assert f.properties("name", "new") is f
    assert f.properties("name") == "new"
    assert f.properties("name", None) is f
    assert f.properties("name") is None

    f.custom_properties("source", "survey")
    assert f.custom_properties("source") == "survey"
    assert f.custom_properties("source", None) is f
    assert f.custom_properties("source") is None

    raw = f._properties_()
    raw["count"] = 3
    assert f.properties("count") == 3
    f._properties_({"copied": {"x": 1}})
    assert raw["copied"]()["x"] == 1
    assert f.properties("copied") == {"x": 1}

    custom = f._custom_properties_()
    custom["tag"] = "live"
    assert f.custom_properties("tag") == "live"
    f._custom_properties_({"other": 2})
    assert custom["other"]() == 2
    with pytest.raises(KeyError):
        custom["type"]
    with pytest.raises(KeyError):
        custom["properties"] = 1
    with pytest.raises(ValueError):
        f.custom_properties({"type": "Feature"})
    with pytest.raises(ValueError):
        f._custom_properties_({"geometry": None})


def test_ojson_nested_values_keep_cpp_handles():
    f = n.Feature(n.Point(1, 2), {"nested": {"x": 1}, "values": [1, 2]})
    props = f._properties_()
    nested = props["nested"]
    assert nested["x"]() == 1
    assert nested["x"].value() == 1
    nested["x"] = 9
    props["values"][0] = 8
    assert f.properties("nested") == {"x": 9}
    assert f.properties("values") == [8, 2]

    f._properties_({"nested": {"x": 7}})
    assert nested["x"]() == 7
    assert props.get("nested")() == {"x": 7}
    assert props.get("missing") is None
    assert props.get("missing", 5) == 5
    with pytest.raises(KeyError):
        props["missing"]


def test_copy_is_value_semantics_for_geojson_and_ojson():
    f = n.Feature(n.Point(1, 2), {"nested": {"x": 1}})
    fc = n.FeatureCollection([f])
    copied_feature = n.Feature(f)
    copied_feature_method = f.copy()
    copied_collection = fc.copy()
    point = n.Point(1, 2)
    copied_point = n.Point(point)
    copied_raw = f._properties_().copy()

    f.properties("nested", {"x": 2})
    f.geometry(n.Point(3, 4))
    fc.features([])
    assert copied_feature.to_dict() == {
        "type": "Feature",
        "geometry": {"type": "Point", "coordinates": [1.0, 2.0]},
        "properties": {"nested": {"x": 1}},
    }
    assert copied_point.to_dict() == {
        "type": "Point",
        "coordinates": [1.0, 2.0],
    }
    assert copied_feature_method.to_dict() == copied_feature.to_dict()
    assert copied_collection.to_dict()["features"][0] == copied_feature.to_dict()
    assert copied_raw() == {"nested": {"x": 1}}

    copied_feature.properties("nested", {"x": 9})
    copied_raw["nested"]["x"] = 8
    assert f.properties("nested") == {"x": 2}


def test_ojson_assignment_uses_value_semantics():
    f = n.Feature(n.Point(1, 2), {"initial": 0})
    props = f._properties_()
    source = n.ojson({"nested": [1]})
    source_dict = {"nested": [2]}
    source_list = [source, {"nested": [3]}]

    props["from_ojson"] = source
    props["from_dict"] = source_dict
    props["from_list"] = source_list
    props["from_none"] = None

    source["nested"][0] = 9
    source_dict["nested"].append(8)
    source_list[1]["nested"].append(7)

    assert props["from_ojson"]() == {"nested": [1]}
    assert props["from_dict"]() == {"nested": [2]}
    assert props["from_list"]() == [{"nested": [1]}, {"nested": [3]}]
    assert props["from_none"]() is None


def test_feature_geometry_is_live_read_only_view():
    f = n.Feature(n.Point(1, 2))
    view = f.geometry()
    assert isinstance(view, n.GeometryView)
    view.custom_properties("source", "survey")
    assert f.geometry().custom_properties("source") == "survey"
    f.geometry(n.LineString([[0, 0], [1, 0]]))
    assert view.geom_type == "LineString"
    with pytest.raises((TypeError, ValueError)):
        view.set_coordinates([[3, 4]])
    with pytest.raises((TypeError, ValueError)):
        view.transform(lambda p: p)


def test_numpy():
    p = n.LineString([[1, 2], [3, 4]])
    a = p.as_numpy()
    p.coordinates([])
    del p
    np.testing.assert_array_equal(a, [[1, 2, 0], [3, 4, 0]])
    assert a.dtype == np.float64 and not a.flags.writeable
    assert n.Point().as_numpy().shape == (0, 3)
    with pytest.raises(ValueError):
        a[0, 0] = 9
    assert not hasattr(n.Point, "to_numpy")


def test_indexed_lines_numpy():
    # Also runs on wasm32, where NumPy indices use four bytes.
    xy = np.empty((2, 1025, 2))
    xy[:, :, 0] = np.arange(1025)
    xy[:, :, 1] = [[0], [10]]
    lines = n.linestrings(xy)
    tree = n.STRtree(lines)
    window = n.box(31.5, -1, 48.25, 1)
    probe = n.Point(32, 2)
    for _ in range(3):
        ids = tree.query(window, predicate="intersects")
        assert ids.dtype == np.intp
        np.testing.assert_array_equal(ids, [0])
        np.testing.assert_array_equal(tree.query(probe, "dwithin", 2), [0])
        assert lines[0].project(probe) == 32
        assert lines[0].intersection(window).length == 16.75
    xy[1, 100, 0] = np.nan
    with pytest.raises(ValueError, match="Non-finite"):
        n.linestrings(xy)


@pytest.mark.parametrize("legacy", [False, True])
def test_index(tmp_path, legacy):
    old = pytest.importorskip("pybind11_geobuf") if legacy else n
    fc = n.FeatureCollection(
        [n.Feature(n.Point(i, i), {"x": i}).id(i + 1) for i in range(30)]
    )
    src, idx = map(str, [tmp_path / "data.pbf", tmp_path / "data.idx"])
    for writer, reader in [(n, old), (old, n)]:
        data = writer.Encoder().encode(fc if writer is n else fc.to_dict())
        with open(src, "wb") as f:
            f.write(data)
        assert writer.GeobufIndex.indexing(src, idx)
        index = reader.GeobufIndex()
        assert index.mmap_init(idx, src)
        assert index.query([1.5, 1.5], [3.5, 3.5]) == {2, 3}
        assert index.decode_feature_of_id("4") is not None
        if reader is n:
            assert index.decode_feature(3).id() == 4
            assert index.decode_feature_of_id("4").properties() == {"x": 3}
            assert n.Decoder().decode(data)[3].id() == 4
        # Windows cannot truncate files while the previous reader maps them.
        del index


def test_empty_feature_in_collection():
    f = n.FeatureCollection([n.Feature(), n.Feature(n.Point(1, 2))])
    assert n.FeatureCollection().from_geobuf(f.to_geobuf()).to_dict() == f.to_dict()
