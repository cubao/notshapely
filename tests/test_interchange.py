import json

import numpy as np
import pytest
import shapely as sh
import notshapely as ns


@pytest.mark.parametrize(
    "text",
    [
        "POINT EMPTY",
        "POINT (1 2)",
        "POINT Z (1 2 3)",
        "MULTIPOINT ((1 2), (3 4))",
        "LINESTRING (1 2, 3 4)",
        "POLYGON ((0 0, 2 0, 2 2, 0 0))",
        "MULTILINESTRING ((0 0, 1 1), (2 2, 3 3))",
        "MULTIPOLYGON (((0 0, 1 0, 1 1, 0 0)))",
        "GEOMETRYCOLLECTION (POINT (1 2), LINESTRING (2 3, 4 5))",
        "GEOMETRYCOLLECTION EMPTY",
    ],
)
def test_interchange(text):
    g = ns.from_wkt(text)
    ref = sh.from_wkt(text)
    if ref.geom_type == "MultiPoint" and sh.geos_version < (3, 12):
        # GEOS 3.11 omits the individual point parentheses.
        assert ns.to_wkt(g) == text
    else:
        assert ns.to_wkt(g) == sh.to_wkt(ref)
    assert sh.from_wkt(g.wkt).equals(ref)
    assert ns.from_wkb(ref.wkb).to_dict() == g.to_dict()
    assert ns.from_wkb(g.wkb_hex).to_dict() == g.to_dict()
    if ref.geom_type == "Point" and sh.__version__.startswith("2.0."):
        # This writer rejects empty points and drops Z. Use the original
        # Shapely coordinates so the reader still has to preserve both.
        coords = sh.get_coordinates(ref, include_z=ref.has_z)
        wire = json.dumps({"type": "Point", "coordinates": coords.ravel().tolist()})
    else:
        wire = sh.to_geojson(ref)
    assert ns.from_geojson(wire).to_dict() == g.to_dict()
    feature = ns.to_geojson(ns.Feature(g))
    if ref.has_z and sh.geos_version < (3, 12):
        # Older readers only accept XY. Compare all three ordinates.
        assert json.loads(feature) == json.loads(wire)
    else:
        assert sh.from_geojson(feature).equals(ref)
    for order in (0, 1):
        for flavor in ("iso", "extended"):
            opts = dict(byte_order=order, flavor=flavor)
            data = ns.to_wkb(ns.Feature(g), **opts)
            assert data == sh.to_wkb(ref, **opts)
            assert ns.from_wkb(data).to_dict() == g.to_dict()
            assert sh.from_wkb(data).equals(ref)


def test_srid():
    p = ns.set_srid(ns.Point(1, 2), 4326)
    data = ns.to_wkb(p, include_srid=True)
    assert sh.get_srid(sh.from_wkb(data)) == ns.get_srid(ns.from_wkb(data)) == 4326
    assert ns.get_srid(ns.from_wkb(p.wkb)) == 0


def test_invalid():
    for fn, value in [
        (ns.from_wkb, b"bad"),
        (ns.from_wkb, "FFAA"),
        (ns.from_wkt, "BAD (1 2)"),
        (ns.from_geojson, "not json"),
    ]:
        with pytest.raises(ValueError):
            fn(value)
        assert fn(value, on_invalid="ignore") is None
    assert ns.from_wkt(["POINT (1 2)", None])[0].x == 1


@pytest.mark.parametrize("order", [0, 1])
@pytest.mark.parametrize("flavor", ["iso", "extended"])
@pytest.mark.parametrize("dim", [2, 3])
def test_wkb_coordinate_blocks(order, flavor, dim):
    text = "GEOMETRYCOLLECTION Z (LINESTRING Z (0 0 7,1.25 -0 9,-3.125 2 8),POLYGON Z ((0 0 1,3 0 2,3 3 3,0 0 1)),LINESTRING Z EMPTY)"
    a, b = ns.from_wkt(text), sh.from_wkt(text)
    opts = dict(byte_order=order, flavor=flavor, output_dimension=dim)
    expected = sh.to_wkb(b, **opts)
    assert ns.to_wkb(a, **opts) == expected
    assert ns.to_wkb(ns.from_wkb(expected), **opts) == expected
    assert (
        ns.to_wkb(ns.from_wkb(expected.hex()), hex=True, **opts)
        == expected.hex().upper()
    )
    for end in [1, 10, 28, len(expected) - 1]:
        with pytest.raises(ValueError):
            ns.from_wkb(expected[:end])


@pytest.mark.parametrize("order", [0, 1])
@pytest.mark.parametrize("xyz", [False, True])
def test_wkb_xy_sequences(order, xyz):
    tag = " Z" if xyz else ""
    opts = dict(byte_order=order, output_dimension=2)
    for count in (2, 3, 4, 5, 6, 7, 8, 9, 1025):
        points = [
            f"{i + 0.5} {-i}.0" + (f" {100 + i}" if xyz else "") for i in range(count)
        ]
        text = f"MULTILINESTRING{tag} (({','.join(points)}),({','.join(points[:2])}))"
        actual = ns.to_wkb(ns.from_wkt(text), **opts)
        reference = sh.to_wkb(sh.from_wkt(text), **opts)
        assert actual == reference
        assert ns.to_wkb(ns.from_wkb(reference), **opts) == reference


@pytest.mark.parametrize("order", ["little", "big"])
def test_truncated_wkb_count(order):
    marker = bytes([order == "little"])
    for code in range(2, 8):
        for encoded in (code, code + 1000, code | 0x80000000):
            data = marker + encoded.to_bytes(4, order) + b"\xff" * 4
            with pytest.raises(
                ValueError, match="Truncated WKB (coordinates|rings|members)"
            ):
                ns.from_wkb(data)
            assert ns.from_wkb(data, on_invalid="ignore") is None


@pytest.mark.parametrize("order", [0, 1])
def test_wkb_minimum_member_sizes(order):
    text = (
        "GEOMETRYCOLLECTION (LINESTRING EMPTY, POLYGON EMPTY, GEOMETRYCOLLECTION EMPTY)"
    )
    expected = sh.to_wkb(sh.from_wkt(text), byte_order=order)
    assert ns.to_wkb(ns.from_wkt(text), byte_order=order) == expected
    assert ns.to_wkb(ns.from_wkb(expected), byte_order=order) == expected
    with pytest.raises(ValueError, match="Truncated WKB members"):
        ns.from_wkb(expected[:-1])


@pytest.mark.parametrize(
    "text",
    [
        "MULTILINESTRING (empty, (1 2, 3 4), EMPTY)",
        "MULTILINESTRING Z (EMPTY, (1 2 3, 4 5 6))",
        "MULTILINESTRING (EMPTY, EMPTY)",
        "MULTIPOLYGON (((0 0, 3 0, 3 3, 0 0)), EMPTY)",
        "MULTIPOLYGON Z (EMPTY, ((0 0 1, 3 0 2, 3 3 3, 0 0 1)))",
        "MULTIPOLYGON ((EMPTY), EMPTY)",
        "POLYGON ((0 0, 3 0, 3 3, 0 0), EMPTY)",
        "GEOMETRYCOLLECTION (MULTIPOLYGON (EMPTY), MULTILINESTRING (EMPTY))",
    ],
)
def test_wkt_empty_members(text):
    actual, reference = ns.from_wkt(text), sh.from_wkt(text)
    assert ns.get_num_geometries(actual) == sh.get_num_geometries(reference)
    assert ns.get_num_coordinates(actual) == sh.get_num_coordinates(reference)
    assert actual.is_empty == reference.is_empty
    expected = reference.wkb
    if reference.has_z and sh.geos_version < (3, 12):
        # GEOS 3.11 drops Z on the first empty member. Use its standalone
        # XYZ encoding and keep the collection header and other bytes intact.
        first = sh.get_geometry(reference, 0)
        assert first.is_empty
        empty_z = sh.from_wkt(f"{first.geom_type} Z EMPTY")
        start = 9  # byte order, type and member count
        end = start + len(first.wkb)
        assert expected[start:end] == first.wkb
        expected = expected[:start] + empty_z.wkb + expected[end:]
    assert actual.wkb == expected
    assert ns.from_wkt(actual.wkt).wkb == expected
    assert ns.from_wkt(ns.from_wkb(reference.wkb).wkt).wkb == expected


@pytest.mark.parametrize(
    "text",
    [
        "POLYGON (EMPTY, (0 0, 3 0, 3 3, 0 0))",
        "MULTIPOINT (EMPTY, (1 2))",
        "MULTILINESTRING (EMPTYX, (1 2, 3 4))",
        "MULTIPOLYGON (EMPTY,)",
    ],
)
def test_wkt_invalid_members(text):
    with pytest.raises(ValueError):
        ns.from_wkt(text)
    assert ns.from_wkt(text, on_invalid="ignore") is None


def test_wkt_number_options_and_nested_output():
    text = "\tgeometrycollection (point (+1.5 -2E+1), linestring (-.125 0.25, 1.25e-6 0))\n"
    ref = sh.from_wkt(text)
    g = ns.from_wkt(text)
    assert g.wkb == ref.wkb
    assert ns.from_wkt(g.wkt).wkb == ref.wkb
    assert ns.to_wkt(ns.Point(-0.0001, 1.25), 2) == "POINT (0 1.25)"
    assert (
        ns.to_wkt(ns.Point(1.5, 0, 3), 2, trim=False, old_3d=True)
        == "POINT (1.50 0.00 3.00)"
    )
    assert ns.to_wkt(ns.Point(0, 2, 4), output_dimension=2) == "POINT (0 2)"
    huge = ns.Point(-1.7976931348623157e308, 0)
    assert ns.from_wkt(ns.to_wkt(huge, 100, False)).wkb == huge.wkb


@pytest.mark.parametrize(
    "text",
    [
        "POINT (1e 2)",
        "POINT (+ 2)",
        "POINT (3)",
        "POINT (0 1e999)",
        "POINT (0x1p2 3)",
        "POINT (-0X1 3)",
        "POINT (1 2) junk",
        "LINESTRING (1 2,)",
        "POINT (1 2\x00)",
    ],
)
def test_invalid_wkt_numbers(text):
    with pytest.raises(ValueError):
        ns.from_wkt(text)
    assert ns.from_wkt(text, on_invalid="ignore") is None


def test_geojson_streaming_preserves_foreign_members():
    data = {
        "name": '转义"字符',
        "coordinates": [[[0, 0, 1], [1, 0, 2], [0, 1, 3], [0, 0, 1]]],
        "extra": {"x": [3, None, False]},
        "type": "Polygon",
    }
    p = ns.from_geojson(json.dumps(data))
    for text in (p.to_json(), ns.to_geojson(ns.Feature(p))):
        assert json.loads(text) == data
        assert list(json.loads(text)) == list(data)
    ring = p.exterior
    assert json.loads(ring.to_json())["type"] == "LinearRing"
    assert json.loads(ns.to_geojson(ring))["type"] == "LineString"


@pytest.mark.parametrize(
    "kind",
    [
        "LineString",
        "MultiPoint",
        "LinearRing",
        "Polygon",
        "MultiLineString",
        "MultiPolygon",
    ],
)
def test_geojson_large_coordinates(kind):
    points = [[i, -i - 0.25, i % 3] for i in range(512)]
    points.append(points[0])
    coords = points
    if kind in ("Polygon", "MultiLineString"):
        coords = [points, []]
    elif kind == "MultiPolygon":
        coords = [[points], [], [points[::-1]]]
    data = {
        "type": kind,
        "coordinates": coords,
        "attrs": {"nested": [False, None, {"key": "路径"}]},
        "id": 2**60 + 1,
        "note": "test",
        "bbox": [0, -512, 511, 0],
    }
    for obj in [data, dict(reversed(data.items()))]:
        payload = json.dumps(obj, ensure_ascii=False)
        assert len(payload) > 4096
        for g in [ns.GeoJSON().from_json(payload), ns.from_geojson(payload)]:
            assert g.has_z
            result = json.loads(g.to_json())
            assert list(result) == list(obj)
            assert result == obj


def test_large_geojson_rejects_malformed_coordinates_and_trailing_data():
    coords = [[i, -i] for i in range(512)]
    data = {"type": "LineString", "coordinates": coords}
    payload = json.dumps(data)
    assert len(payload) > 4096
    assert ns.from_geojson(payload + " \n").to_dict() == data
    invalid = [payload[:-2], payload + "{}", payload + "x"]
    for point in [None, [1], [1, None], [1, "2"], [1, 2, 3, 4]]:
        data["coordinates"] = coords + [point]
        invalid.append(json.dumps(data))
    for text in invalid:
        with pytest.raises(ValueError):
            ns.from_geojson(text)
        assert ns.from_geojson(text, on_invalid="ignore") is None


@pytest.mark.parametrize(
    "token",
    [
        "-0.0",
        "5e-324",
        "-2.2250738585072014e-308",
        "1.7976931348623157e+308",
        "1.00000000000000011102230246251565404236316680908203125",
        "1.00000000000000011102230246251565404236316680908203126",
        "123456789012345678901234567890.125e-25",
    ],
)
def test_decimal_parsing(token):
    expected = float(token).hex()
    assert ns.from_wkt(f"POINT ({token} 2)").x.hex() == expected
    # Exercise both the ordered DOM and the large-coordinate cursor.
    for pad in ["", "x" * 4096]:
        data = (
            '{"type":"LineString","coordinates":[[' + token + ",2],[0,1]],"
            '"details":{"value":' + token + ',"id":18446744073709551615},'
            '"pad":"' + pad + '"}'
        )
        for g in [ns.from_geojson(data), ns.GeoJSON().from_json(data)]:
            assert g.as_numpy()[0, 0].hex() == expected
            attrs = g.custom_properties()
            assert list(attrs) == ["details", "pad"]
            assert attrs["details"]["value"].hex() == expected
            assert attrs["details"]["id"] == 2**64 - 1


def test_number_syntax_and_range():
    assert ns.from_wkt("POINT (+.25 -1.E+2)").coordinates() == [0.25, -100]
    for token in ["--1", "+-1", "+ 1", "1e-", "1e-9999", "inf", "-nan"]:
        assert ns.from_wkt(f"POINT ({token} 2)", on_invalid="ignore") is None
    for token in ["+1", ".25", "1.", "01", "1e-", "NaN", "Infinity"]:
        text = '{"type":"Point","coordinates":[' + token + ",2]}"
        assert ns.from_geojson(text, on_invalid="ignore") is None
    data = '{"type":"Point","coordinates":[-1e-9999,0],"big":1e9999}'
    point = ns.from_geojson(data)
    assert point.x.hex() == (-0.0).hex()
    assert point.custom_properties()["big"] == "1e9999"


def test_geojson_double_round_trip():
    rng = np.random.default_rng(4401)
    values = rng.bit_generator.random_raw(8192).view(np.float64)
    values = values[np.isfinite(values)]
    limits = [
        5e-324,
        -2.2250738585072014e-308,
        1.7976931348623157e308,
        1e-4,
        1e-5,
        1e6,
        1e16,
        1e17,
        -0.0,
        0.0,
    ]
    a = np.concatenate([limits, values[: 2 * (len(values) // 2)]]).reshape(-1, 2)
    line = ns.LineString(a)
    for text in [line.to_json(), ns.to_geojson(line)]:
        coords = json.loads(text)["coordinates"]
        np.testing.assert_array_equal(coords, a)
        np.testing.assert_array_equal(ns.get_coordinates(ns.from_geojson(text)), a)
    # jsoncons emits floating-point coordinates even for whole numbers.
    assert ns.from_wkt("POINT (-0 2)").to_json().endswith('"coordinates":[0.0,2.0]}')
    raw = sh.to_wkb(sh.LineString([(0, 1), (float("inf"), 2)]))
    assert json.loads(ns.to_geojson(ns.from_wkb(raw)))["coordinates"][1] == [None, 2]


@pytest.mark.parametrize("order", [0, 1])
@pytest.mark.parametrize("dim", [2, 3])
@pytest.mark.parametrize("srid", [False, True])
def test_wkb_nested_layout(order, dim, srid):
    text = (
        "GEOMETRYCOLLECTION Z (POINT Z EMPTY,"
        "MULTIPOINT Z ((1 2 3), (3 -4 5)),"
        "MULTILINESTRING Z ((0 0 1,1 2 3),(4 5 6,7 8 9)),"
        "MULTIPOLYGON Z (((0 0 1,5 0 2,5 5 3,0 0 1),"
        "(2 1 4,3 1 5,3 2 6,2 1 4))),"
        "GEOMETRYCOLLECTION Z (POINT Z (9 8 7)))"
    )
    a, b = [lib.set_srid(lib.from_wkt(text), 4326) for lib in [ns, sh]]
    options = dict(byte_order=order, output_dimension=dim, include_srid=srid)
    expected = sh.to_wkb(b, **options)
    assert ns.to_wkb(a, **options) == expected
    assert ns.to_wkb(ns.Feature(a), **options) == expected
    assert ns.to_wkb(a, hex=True, **options) == expected.hex().upper()
    assert ns.to_wkb(ns.from_wkb(expected), **options) == expected
    assert a.wkb == sh.to_wkb(b)
    assert a.wkb_hex == sh.to_wkb(b, hex=True)


@pytest.mark.parametrize(
    "code, kind, members",
    [
        (4, "MULTIPOINT", ["POINT (1 2)", "POINT (3 4)"]),
        (5, "MULTILINESTRING", ["LINESTRING EMPTY", "LINESTRING (1 2,3 4)"]),
        (6, "MULTIPOLYGON", ["POLYGON ((0 0,2 0,1 1,0 0))", "POLYGON EMPTY"]),
    ],
)
def test_wkb_mixed_member_byte_orders(code, kind, members):
    prefix = b"\x01" + code.to_bytes(4, "little")
    parts = [
        sh.to_wkb(sh.from_wkt(text), byte_order=i) for i, text in enumerate(members)
    ]
    data = prefix + len(parts).to_bytes(4, "little") + b"".join(parts)
    obj = ns.from_wkb(data)
    assert obj.geom_type.upper() == kind
    assert obj.wkb == sh.from_wkb(data).wkb
    one = prefix + (1).to_bytes(4, "little")
    other = "POINT (1 2)" if code != 4 else "LINESTRING (0 0,1 1)"
    for invalid in [prefix + b"\xff" * 4, data[:-1], one + sh.from_wkt(other).wkb]:
        with pytest.raises(ValueError):
            ns.from_wkb(invalid)
        assert ns.from_wkb(invalid, on_invalid="ignore") is None


@pytest.mark.parametrize("format", ["wkt", "wkb", "geojson"])
def test_read_strided_repeated_values_and_invalid_slots(format):
    text = ["POINT (1 2)", "LINESTRING (0 1, 3 4)", None]
    reference = sh.from_wkt(text)
    payload = getattr(sh, "to_" + format)(reference)
    items = np.empty(4, dtype=object)
    items[:3] = payload
    items[3] = b"invalid" if format == "wkb" else "invalid"
    data = np.broadcast_to(items[::-1], (5, 2, 4)).transpose(0, 2, 1)
    read = getattr(ns, "from_" + format)
    with pytest.raises(ValueError):
        read(data)
    result = read(data, on_invalid="ignore")
    assert result.shape == data.shape and result.dtype == np.object_
    for i in np.ndindex(result.shape):
        item = result[i]
        index = 3 - i[1]
        if index >= 2:
            assert item is None
        else:
            assert sh.equals(sh.from_wkb(ns.to_wkb(item)), reference[index])
    result[0, 3, 0].set_coordinates([[3, 4]])
    assert result[0, 3, 1].x == 1
    assert read(items[:1].reshape(())).x == 1
    assert read(items[2:3].reshape(())) is None
    assert read(data[:0]).shape == data[:0].shape


@pytest.mark.parametrize(
    "name", ["geom_type", "is_valid_reason", "to_geojson", "get_num_coordinates"]
)
def test_strided_object_and_count_results(name):
    text = ["POINT (1 2)", "LINESTRING (0 1, 3 4)", "POLYGON EMPTY", None]
    rows = ns.from_wkt(text)
    rows[0] = ns.Feature(rows[0]).geometry()
    data = np.broadcast_to(rows[::-1], (2, 7, 4)).transpose(1, 0, 2)
    fn = getattr(ns, name)
    result = fn(data)
    assert result.shape == data.shape
    assert result.dtype == (np.int32 if name == "get_num_coordinates" else np.object_)
    for idx in np.ndindex(data.shape):
        assert result[idx] == fn(data[idx])
    for i in range(len(rows)):
        assert fn(rows[i : i + 1].reshape(())) == fn(rows[i])
    assert fn(data[:0]).shape == data[:0].shape


def test_relate_broadcast_string_results():
    text = ["POINT (1 2)", "POINT (4 5)", None]
    left, ref = ns.from_wkt(text), sh.from_wkt(text)
    result = ns.relate(left[::-1, None], left)
    assert result.dtype == np.object_
    np.testing.assert_array_equal(result, sh.relate(ref[::-1, None], ref))
