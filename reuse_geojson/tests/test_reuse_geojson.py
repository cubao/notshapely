"""Exercise the wire boundary between two independent nanobind extensions."""

import subprocess
import sys

import pytest

import notshapely as ns
import reuse_geojson as reuse


def test_import_without_notshapely():
    subprocess.run(
        [
            sys.executable,
            "-I",
            "-c",
            """
import sys
import reuse_geojson as reuse

point = {"type": "Point", "coordinates": [1, 2]}
assert reuse.geobuf2geojson(reuse.geojson2geobuf(point)) == point
assert "notshapely" not in sys.modules
assert "numpy" not in sys.modules
""",
        ],
        check=True,
    )


def check_exchange(obj, expected):
    wire = obj.to_geobuf()
    assert reuse.geobuf2geojson(wire) == expected
    for data in (obj.to_dict(), obj.to_json(), obj.to_msgpack()):
        encoded = reuse.geojson2geobuf(data)
        assert isinstance(encoded, bytes)
        assert encoded == wire
        assert ns.GeoJSON().from_geobuf(encoded).to_dict() == expected


def check_brief(obj, expected):
    assert reuse.geojson_brief(geojson=obj.to_dict()) == expected
    assert reuse.geojson_brief(geojson=obj.to_json()) == expected
    assert reuse.geojson_brief(msgpack=obj.to_msgpack()) == expected
    assert reuse.geojson_brief(geobuf=obj.to_geobuf()) == expected


def test_nested_collection_and_ordered_properties():
    props = {
        "城市": "苏州",
        "nested": [None, True, {"b": False, "a": "a\x00b"}],
        "max": 2**64 - 1,
        "min": -(2**63),
        "ratio": -3.25,
    }
    geometry = ns.GeometryCollection(
        [
            ns.Point(1, 8, 0).custom_properties({"source": "gps"}),
            ns.LineString([(-3, 4, 2), (6.12345678, -2, -5)]),
        ]
    )
    feature = ns.Feature(geometry, props).id("A").custom_properties({"tag": 4})
    collection = ns.FeatureCollection([feature, ns.Feature().id(-7)])
    collection.custom_properties({"bbox": [0, 0, 0, 0], "note": {"use": "test"}})
    check_exchange(collection, collection.to_dict())
    decoded = reuse.geobuf2geojson(collection.to_geobuf())
    values = decoded["features"][0]["properties"]
    assert list(values) == list(props)
    assert list(values["nested"][2]) == ["b", "a"]
    check_brief(
        collection,
        {
            "type": "FeatureCollection",
            "num_features": 2,
            "num_coordinates": 3,
            "has_z": True,
            "bbox": [-3, -2, 6.12345678, 8],
        },
    )


ring = [(0, 0), (3, 0), (0, 3), (0, 0)]


@pytest.mark.parametrize(
    "obj",
    [
        ns.Point(1, 2, 0),
        ns.Point(1, 2),
        ns.MultiPoint(ring),
        ns.LineString(ring),
        ns.MultiLineString([ring, ring]),
        ns.Polygon([ring]),
        ns.MultiPolygon([[ring], [ring]]),
        ns.GeometryCollection([ns.Point(1, 2), ns.Polygon([ring])]),
        ns.Feature(ns.LineString(ring), {"enabled": True}).id(42),
        ns.Point(),
        ns.GeometryCollection(),
        ns.Feature(),
        ns.FeatureCollection(),
    ],
)
def test_round_trip_and_summary(obj):
    value = obj.to_dict()
    check_exchange(obj, value)
    xyz = obj.as_numpy()
    bbox = None
    if len(xyz):
        bbox = [*xyz[:, :2].min(axis=0), *xyz[:, :2].max(axis=0)]
    check_brief(
        obj,
        {
            "type": value["type"],
            "num_features": int(value["type"] == "Feature"),
            "num_coordinates": len(xyz),
            "has_z": obj.has_z if len(xyz) else False,
            "bbox": bbox,
        },
    )


def test_geobuf_dimensions_and_precision():
    obj = ns.GeometryCollection([ns.Point(1, 2), ns.Point(2.123456789, 3, 4)])
    expected = {
        "type": "GeometryCollection",
        "geometries": [
            {"type": "Point", "coordinates": [1, 2, 0]},
            {"type": "Point", "coordinates": [2.12345679, 3, 4]},
        ],
    }
    check_exchange(obj, expected)
    xy = reuse.geobuf2geojson(obj.to_geobuf(only_xy=True, precision=2))
    assert xy["geometries"][1]["coordinates"] == [2.12, 3]


def test_streaming_json_reader():
    line = ns.LineString([(i / 8, -i) for i in range(1024)])
    line.custom_properties({"survey": {"ok": True}})
    assert len(line.to_json()) > 4096
    check_exchange(line, line.to_dict())


def test_argument_contract():
    point = ns.Point(1, 2)
    assert reuse.geojson_brief(
        geojson=point.to_dict(), geobuf=None, msgpack=None
    ) == reuse.geojson_brief(geojson=point.to_json())
    with pytest.raises(ValueError, match="exactly one"):
        reuse.geojson_brief()
    with pytest.raises(ValueError, match="exactly one"):
        reuse.geojson_brief(geobuf=b"", geojson=point.to_dict())
    with pytest.raises(TypeError):
        reuse.geojson_brief(point.to_json())
    with pytest.raises(TypeError):
        reuse.geojson_brief(geojson=point.to_msgpack())
    with pytest.raises(TypeError):
        reuse.geojson_brief(msgpack=point.to_json())
    with pytest.raises(TypeError):
        reuse.geobuf2geojson(point.to_dict())
    with pytest.raises(TypeError):
        reuse.geojson2geobuf(point)
    with pytest.raises(TypeError):
        reuse.geojson2geobuf({"type": "Feature", "geometry": point})
    with pytest.raises(TypeError):
        reuse.geojson2geobuf({**point.to_dict(), 1: True})


def test_invalid_payloads():
    point = ns.Point(1, 2)
    with pytest.raises(ValueError):
        reuse.geojson_brief(geojson="null")
    with pytest.raises(ValueError):
        reuse.geojson_brief(geojson={})
    with pytest.raises(ValueError):
        reuse.geojson2geobuf('{"type":')
    with pytest.raises(ValueError):
        reuse.geojson2geobuf(point.to_json().encode())
    with pytest.raises(ValueError):
        reuse.geojson_brief(msgpack=point.to_msgpack()[:-1])
    with pytest.raises(ValueError):
        reuse.geobuf2geojson(b"")
    with pytest.raises(ValueError):
        reuse.geobuf2geojson(point.to_geobuf()[:-1])


def test_invalid_dict_values():
    point = ns.Point(1, 2).to_dict()
    with pytest.raises(ValueError, match="Non-finite"):
        reuse.geojson2geobuf({**point, "n": float("nan")})
    for n in [2**64, -(2**63) - 1]:
        with pytest.raises(OverflowError):
            reuse.geojson2geobuf({**point, "n": n})
    point["loop"] = point
    with pytest.raises(ValueError, match="nested"):
        reuse.geojson2geobuf(point)
