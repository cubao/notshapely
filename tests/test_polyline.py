import struct

import numpy as np
import pytest
import notshapely as ns


def test_google_example_and_features():
    coords = [(-120.2, 38.5), (-120.95, 40.7), (-126.453, 43.252)]
    encoded = "_p~iF~ps|U_ulLnnqC_mqNvxq`@"
    line = ns.LineString(coords)
    feature = ns.Feature(line, {"id": 7})
    for g in [line, feature]:
        assert g.to_polyline() == ns.to_polyline(g) == encoded
    decoded = ns.from_polyline(encoded)
    assert isinstance(decoded, ns.LineString) and not decoded.has_z
    np.testing.assert_array_equal(ns.get_coordinates(decoded), coords)
    assert feature.properties() == {"id": 7}


@pytest.mark.parametrize("precision", range(12))
@pytest.mark.parametrize("z_precision", [None, *range(12)])
def test_roundtrip_independent_precision(precision, z_precision):
    rng = np.random.default_rng(214)
    coords = rng.uniform([-180, -90, -500], [180, 90, 8500], (256, 3))
    coords[0] = [-180, -90, -499.5]
    coords[1] = [180, 90, 8456.75]
    # At high precision, both scaling and restoring Z can round.
    coords[2:4, 2] = [7268.1976402418495, 3553.8347213070847]
    coords[-1] = coords[-2]
    line = ns.LineString(coords)
    options = dict(precision=precision, z_precision=z_precision)
    encoded = ns.to_polyline(line, **options)
    decoded = ns.from_polyline(encoded, **options)
    assert decoded.has_z == (z_precision is not None)
    assert decoded.to_polyline(**options) == encoded
    powers = [precision, precision]
    if z_precision is not None:
        powers.append(z_precision)
    scale = 10.0 ** np.array(powers)
    values = coords[:, : len(powers)]
    scaled = values * scale
    lower = np.floor(scaled)
    expected = (lower + (scaled - lower >= 0.5)) / scale
    actual = ns.get_coordinates(decoded, include_z=decoded.has_z)
    np.testing.assert_array_equal(actual, expected)
    # Half a quantization unit plus half an ULP at each float operation.
    bound = (0.5 + 0.5 * np.spacing(abs(scaled))) / scale + 0.5 * np.spacing(
        abs(expected)
    )
    assert np.all(abs(actual - values) <= bound)
    np.testing.assert_array_equal(line.as_numpy(), coords)


def test_wire_order_half_ties_and_single_point():
    line = ns.LineString([[1, 2, -3], [2, 4, -2]])
    assert line.to_polyline(precision=0, z_precision=0) == "CADCAA"
    assert line.to_polyline(precision=0) == "CACA"
    p = ns.from_polyline("CAD", precision=0, z_precision=0)
    assert isinstance(p, ns.Point) and (p.x, p.y, p.z) == (1, 2, -3)
    assert ns.Feature(p).to_polyline(precision=0, z_precision=0) == "CAD"
    q = ns.from_polyline("CA", precision=0)
    assert (q.x, q.y, q.has_z) == (1, 2, False)
    opts = dict(precision=0, z_precision=1)
    a = ns.LineString([[0.5, -0.5, 1.25], [-1.5, 1.5, -1.25]])
    b = ns.from_polyline(a.to_polyline(**opts), **opts)
    np.testing.assert_array_equal(b.as_numpy(), [[1, 0, 1.3], [-1, 2, -1.2]])
    assert ns.Point(np.nextafter(0.5, 0), -0.5).to_polyline(precision=0) == "??"


def test_empty_and_unsupported_types():
    assert ns.Point().to_polyline() == ns.LineString().to_polyline() == ""
    for z in [None, 0, 3]:
        empty = ns.from_polyline("", z_precision=z)
        assert isinstance(empty, ns.LineString) and empty.is_empty
        assert empty.has_z == (z is not None)
        assert empty.to_polyline(z_precision=z) == ""
    for geometry in [
        ns.box(0, 0, 1, 1),
        ns.MultiPoint([[1, 2]]),
        ns.GeometryCollection(),
    ]:
        with pytest.raises(ValueError):
            ns.to_polyline(geometry)
    with pytest.raises(ValueError):
        ns.Point(1, 2).to_polyline(z_precision=2)


@pytest.mark.parametrize("option", ["precision", "z_precision"])
@pytest.mark.parametrize("value", [-1, 12, 2**80, 2.5, True, "5"])
def test_invalid_precision(option, value):
    with pytest.raises((ValueError, TypeError)):
        ns.to_polyline(ns.Point(0, 0, 0), **{option: value})
    with pytest.raises((ValueError, TypeError)):
        ns.from_polyline("", **{option: value})


@pytest.mark.parametrize(
    "data",
    [
        "?",
        "??@",
        "??_",
        "??_?",
        "??\x00",
        "气",
        "?!",
        "\x7f?",
        "_" * 13,
        "~" * 12 + "O?",
    ],
)
def test_bad_stream(data):
    with pytest.raises(ValueError):
        ns.from_polyline(data)


def test_range_and_truncation():
    with pytest.raises(ValueError):
        ns.from_polyline("??", z_precision=2)
    # The most negative int64 maps to all 64 bits set. A subsequent -1
    # would overflow the running coordinate even though each delta fits.
    minimum = "~" * 12 + "N?"
    p = ns.from_polyline(minimum, precision=0)
    assert p.y == -(2**63) and p.to_polyline(precision=0) == minimum
    for data in [minimum + "@?", "}" + "~" * 11 + "N?A?"]:
        with pytest.raises(ValueError, match="overflow"):
            ns.from_polyline(data)
    with pytest.raises(ValueError, match="overflow"):
        ns.LineString([[-8e18, 0], [8e18, 0]]).to_polyline(precision=0)
    for point in [ns.Point(2**63, 0), ns.Point(1, 2, 1e300)]:
        with pytest.raises(ValueError):
            point.to_polyline(precision=0, z_precision=5 if point.has_z else None)


@pytest.mark.parametrize("value", [np.inf, -np.inf, np.nan])
def test_non_finite_coordinates(value):
    data = struct.pack("<BII4d", 1, 2, 2, 0, 0, value, 1)
    line = ns.from_wkb(data)
    with pytest.raises(ValueError):
        line.to_polyline()


def test_full_width_deltas_across_buffer_boundaries():
    zero = [0, 0, 0]
    points = [zero, [-(2**62)] * 3] * 49 + [zero]
    options = dict(precision=0, z_precision=0)
    encoded = ns.LineString(points).to_polyline(**options)
    negative = "~" * 12 + "F"
    positive = "_" * 12 + "G"
    assert encoded == "???" + (negative * 3 + positive * 3) * 49
    np.testing.assert_array_equal(
        ns.from_polyline(encoded, **options).as_numpy(), points
    )


def test_polyline_group_transitions():
    # Zigzag values 0, 30, 31, 32, 33, 1022, 1023, 1024, 1025.
    steps = [0, 15, -16, 16, -17, 511, -512, 512, -513] * 101
    xy = np.column_stack([np.zeros(len(steps)), np.cumsum(steps)])
    payload = "??]?^?_@?`@?}^?~^?__@?`_@?" * 101
    assert ns.LineString(xy).to_polyline(precision=0) == payload
    decoded = ns.from_polyline(payload, precision=0)
    np.testing.assert_array_equal(ns.get_coordinates(decoded), xy)
    for a, b in [(0, -(2**63)), (2**62, -(2**62))]:
        line = ns.LineString([(a, 0), (b, 0)])
        data = line.to_polyline(precision=0)
        np.testing.assert_array_equal(
            ns.from_polyline(data, precision=0).as_numpy(), line.as_numpy()
        )
        with pytest.raises(ValueError, match="overflow"):
            ns.LineString([(b, 0), (a, 0)]).to_polyline(precision=0)
