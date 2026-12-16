import json

import pytest

import notshapely as ns


@pytest.mark.parametrize("precision", [0, 1, 3, 6, 8])
@pytest.mark.parametrize("opts", [{}, {"only_xy": True}, {"round_z": 1}])
def test_cross_codec(precision, opts, tmp_path):
    legacy = pytest.importorskip("pybind11_geobuf")
    f = ns.Feature(
        ns.LineString([[-1.25, 2.123456789, 4.123], [0.5, -3.125, -1.25]]),
        {"s": "中文", "neg": -4, "nested": [1, False, {"a": None}]},
    ).id(-2)
    fc = ns.FeatureCollection([f])
    for obj in [f.geometry(), f, fc]:
        ref = legacy.geojson.GeoJSON().from_rapidjson(legacy.rapidjson(obj.to_dict()))
        old = ref.to_geobuf(precision=precision, **opts)
        new = obj.to_geobuf(precision=precision, **opts)
        assert (
            ns.GeoJSON().from_geobuf(old).to_dict()
            == ns.GeoJSON().from_geobuf(new).to_dict()
        )
        assert json.loads(legacy.Decoder().decode(new)) == json.loads(
            legacy.Decoder().decode(old)
        )
        assert ns.Encoder(max_precision=10**precision, **opts).encode(obj) == new
        path = tmp_path / "data.pbf"
        assert obj.dump(path, precision=precision, **opts) is obj
        assert path.read_bytes() == new


def test_memory_index(tmp_path):
    fc = ns.FeatureCollection(
        [ns.Feature(ns.Point(i + 0.12345678, i), {"a": i}).id(i) for i in range(12)]
    )
    data = fc.to_geobuf()
    idx = ns.GeobufIndex.indexing(data)
    assert isinstance(idx, bytes) and idx == ns.GeobufIndex.indexing_bytes(data)
    tree = ns.GeobufIndex()
    assert tree.init(idx, data)
    assert tree.query([2, 2], [3, 3]) == {2}
    assert tree.decode_feature_of_id("3").to_dict() == fc[3].to_dict()
    with pytest.raises(ValueError):
        tree.init(idx, data[:-1])
    assert tree.decode_feature(0).to_dict() == fc[0].to_dict()
    src, dst = tmp_path / "data.pbf", tmp_path / "data.idx"
    src.write_bytes(data)
    ns.GeobufIndex.indexing(src, dst)
    assert dst.read_bytes() == idx


def test_precision():
    p = ns.Point(-1.25, 2.123456789, 3.456)
    assert ns.GeoJSON().from_geobuf(p.to_geobuf(precision=1, only_xy=True)).to_dict()[
        "coordinates"
    ] == [-1.2, 2.1]
    assert ns.GeoJSON().from_geobuf(p.to_geobuf()).to_dict()["coordinates"] == [
        -1.25,
        2.12345679,
        3.456,
    ]
    with pytest.raises(ValueError):
        p.to_geobuf(precision=-1)
