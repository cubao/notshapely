import json
from copy import deepcopy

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


def test_packed_coordinate_fields():
    # A LineString with precision zero and three packed fields. The empty
    # middle field preserves the previous point for the final signed deltas.
    data = bytes.fromhex("18 00 32 0d 08 02 1a 02 01 04 1a 00 1a 03 04 93 03")
    line = ns.GeoJSON().from_geobuf(data)
    assert line.to_dict()["coordinates"] == [[-1, 2], [1, -200]]

    # The next field cannot finish a truncated varint in the first field.
    truncated = bytes.fromhex("18 00 32 08 08 02 1a 01 80 1a 01 00")
    overlong = bytes.fromhex("18 00 32 0f 08 02 1a 0b") + b"\x80" * 10 + b"\x00"
    for invalid in (truncated, overlong):
        with pytest.raises(RuntimeError):
            ns.GeoJSON().from_geobuf(invalid)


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


@pytest.mark.parametrize(
    "text",
    [
        "POINT (3.12345678 -2.25)",
        "MULTIPOINT ((1 2),(3 4))",
        "LINESTRING (0 1,2 3)",
        "MULTILINESTRING ((0 1,2 3),(5 6,7 8))",
        "POLYGON ((0 0,0 4,4 4,4 0,0 0),(1 1,2 1,2 2,1 1))",
        "MULTIPOLYGON (((0 0,2 0,0 2,0 0)),((4 4,6 4,4 6,4 4)))",
        "GEOMETRYCOLLECTION (POINT (1 2),LINESTRING (3 4,5 6))",
    ],
)
def test_roundtrip_through_legacy(text):
    legacy = pytest.importorskip("pybind11_geobuf")
    g = ns.from_wkt(text)
    props = {
        "name": "苏州",
        "obj": {"a": [1, False, None]},
        "count": 2**40,
        "temperature": -1.25,
    }
    feature = ns.Feature(g, props).id("test")
    for obj in (g, feature, ns.FeatureCollection([feature])):
        wire = obj.to_geobuf()
        back = legacy.geojson.GeoJSON().from_geobuf(wire).to_geobuf()
        assert ns.GeoJSON().from_geobuf(back).to_dict() == obj.to_dict()
        other = legacy.Encoder(max_precision=10**8).encode(obj.to_dict())
        decoded = ns.GeoJSON().from_geobuf(other)
        assert decoded.to_dict() == obj.to_dict()
        assert json.loads(legacy.Decoder().decode(decoded.to_geobuf())) == json.loads(
            legacy.Decoder().decode(other)
        )


def test_encoder_dict():
    encoder = ns.Encoder(max_precision=1000, round_z=1)
    g = ns.Point(1.123456, 2, 3.45)
    assert encoder.max_precision() == 1000
    assert encoder.round_z() == 1
    assert not encoder.only_xy()
    assert encoder.encode(g.to_dict()) == g.to_geobuf(precision=3, round_z=1)


@pytest.mark.parametrize(
    "geometry, expected",
    [
        (
            {
                "type": "Polygon",
                "coordinates": [
                    [[0, 0], [0, 4], [4, 4], [4, 0]],
                    [[1, 1], [2, 1], [2, 2], [1, 2]],
                ],
            },
            {
                "type": "Polygon",
                "coordinates": [
                    [[0, 0], [0, 4], [4, 4], [4, 0], [0, 0]],
                    [[1, 1], [2, 1], [2, 2], [1, 2], [1, 1]],
                ],
            },
        ),
        (
            {
                "type": "MultiPolygon",
                "coordinates": [
                    [[[0, 0], [2, 0], [0, 2]]],
                    [[[4, 4], [6, 4], [4, 6]]],
                ],
            },
            {
                "type": "MultiPolygon",
                "coordinates": [
                    [[[0, 0], [2, 0], [0, 2], [0, 0]]],
                    [[[4, 4], [6, 4], [4, 6], [4, 4]]],
                ],
            },
        ),
    ],
)
def test_encoder_accepts_unclosed_rings(geometry, expected):
    original = deepcopy(geometry)
    wire = ns.Encoder().encode(geometry)
    assert ns.GeoJSON().from_geobuf(wire).to_dict() == expected
    assert geometry == original


def test_custom_properties_with_legacy():
    legacy = pytest.importorskip("pybind11_geobuf")
    point = ns.Point(1, 2, 3).custom_properties({"extra": [1, False, "hi"]})
    feature = (
        ns.Feature(point, {"name": "local"})
        .id(7)
        .custom_properties({"info": {"a": 3}, "name": "extra"})
    )
    fc = ns.FeatureCollection([feature]).custom_properties({"source": "other"})
    for obj in (point, feature, fc):
        expected = obj.to_dict()
        data = legacy.Encoder().encode(expected)
        assert ns.GeoJSON().from_geobuf(data).to_dict() == expected
        assert json.loads(legacy.Decoder().decode(obj.to_geobuf())) == expected
