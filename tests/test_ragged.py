import notshapely as ns
import shapely as sh
import numpy as np
import pytest


CASES = [
    ["POINT (1 2)", "POINT EMPTY", "POINT Z (1 2 3)", None],
    ["POINT (1 2)", "MULTIPOINT ((1 1), (3 4))", "MULTIPOINT EMPTY", None],
    ["LINESTRING (0 0, 3 4)", "LINESTRING Z (2 1 1, 3 3 4)", "LINESTRING EMPTY", None],
    [
        "MULTILINESTRING ((0 0, 3 4), (5 5, 6 6))",
        "LINESTRING (1 2, 3 4)",
        "MULTILINESTRING EMPTY",
        None,
    ],
    [
        "POLYGON ((0 0, 5 0, 5 5, 0 5, 0 0), (1 1, 2 1, 2 2, 1 1))",
        "POLYGON EMPTY",
        "POLYGON ((5 5, 7 5, 5 7, 5 5))",
        None,
    ],
    [
        "MULTIPOLYGON (((0 0, 2 0, 0 2, 0 0)), ((4 4, 6 4, 4 6, 4 4)))",
        "POLYGON ((1 1, 3 1, 1 3, 1 1))",
        "MULTIPOLYGON EMPTY",
        None,
    ],
]


@pytest.mark.parametrize("texts", CASES)
@pytest.mark.parametrize("z", [None, True, False])
def test_ragged(texts, z):
    items, ref = ns.from_wkt(texts), sh.from_wkt(texts)
    items.flags.writeable = False
    typ, coords, offsets = ns.to_ragged_array(items, include_z=z)
    expected = sh.to_ragged_array(ref, include_z=z)
    assert typ == expected[0]
    np.testing.assert_array_equal(coords, expected[1])
    assert coords.dtype == np.float64 and coords.flags.c_contiguous
    assert len(offsets) == len(expected[2])
    coords.flags.writeable = False
    for actual, want in zip(offsets, expected[2]):
        assert actual.dtype == np.int32
        np.testing.assert_array_equal(actual, want)
        actual.flags.writeable = False
    decoded = ns.from_ragged_array(typ, coords, offsets)
    assert decoded.dtype == object and decoded.shape == items.shape
    for actual, original, other in zip(decoded, items, ref):
        if original is None or original.is_empty:
            assert actual.is_empty
        else:
            np.testing.assert_array_equal(
                ns.get_coordinates(actual, include_z=coords.shape[1] == 3),
                sh.get_coordinates(other, include_z=coords.shape[1] == 3),
            )
            assert actual.equals(original)
        assert ns.get_type_id(actual) == typ


@pytest.mark.parametrize("texts", CASES[1:])
def test_sliced_outer_offsets_and_independent_output(texts):
    items = ns.from_wkt(texts)
    typ, coords, offsets = ns.to_ragged_array(items)
    for subset in (slice(1, None), slice(None, -1), slice(1, 2)):
        selection = offsets[:-1] + (offsets[-1][subset],)
        result = ns.from_ragged_array(typ, coords, selection)
        first = subset.start or 0
        assert len(result) == len(selection[-1]) - 1
        for geom, item in zip(result, items[first:]):
            if item is None:
                assert geom.is_empty
            else:
                assert geom.equals(item)
    sliced = offsets[:-1] + (offsets[-1][1:3],)
    decoded = ns.from_ragged_array(typ, coords, sliced)
    coords[:] = -1
    assert decoded[0].equals(items[1])


@pytest.mark.parametrize(
    "text", ["POINT Z EMPTY", "LINESTRING Z EMPTY", "POLYGON Z EMPTY"]
)
def test_empty_dimensions_and_padding(text):
    geom = ns.from_wkt(text)
    expected = sh.to_ragged_array([sh.from_wkt(text)])[1]
    np.testing.assert_array_equal(ns.to_ragged_array([geom])[1], expected)
    assert ns.to_ragged_array([geom], include_z=True)[1].shape[1] == 3


@pytest.mark.parametrize("typ", [ns.GeometryType.POLYGON, ns.GeometryType.MULTIPOLYGON])
def test_ragged_closes_open_rings_and_rejects_short_rings(typ):
    coords = np.array([[0, 0, 1], [2, 0, 2], [2, 2, 3]], dtype=float)
    outer = ([0, 1],) * (1 if typ == ns.GeometryType.POLYGON else 2)
    original = coords.copy()
    result = ns.from_ragged_array(typ, coords, ([0, 3], *outer))[0]
    np.testing.assert_equal(result.as_numpy(), np.vstack([coords, coords[0]]))
    np.testing.assert_equal(coords, original)
    with pytest.raises(ValueError, match="ring"):
        ns.from_ragged_array(typ, coords[:2], ([0, 2], *outer))


@pytest.mark.parametrize(
    "offsets",
    [
        (),
        ([],),
        ([-1, 2],),
        ([0, 3, 2],),
        ([0, 4],),
        ([[0, 2]],),
        ([0.0, 2.0],),
        ([False, True],),
        (np.array([0, 2**64 - 1], dtype=np.uint64),),
        ([0, 2], [0, 1]),
    ],
)
def test_invalid_offsets(offsets):
    with pytest.raises(ValueError, match="offset"):
        ns.from_ragged_array(ns.GeometryType.LINESTRING, [[0, 0], [1, 1]], offsets)


def test_strided_offsets_and_mixed_feature_input():
    coords = np.arange(24.0).reshape(4, 6)[:, ::2]
    raw = np.ndarray(6, dtype=">i8", buffer=bytearray(49), offset=1)
    raw[::2] = [0, 2, 4]
    items = ns.from_ragged_array(1, coords, (raw[::2],))
    feature = ns.Feature(items[0], {"name": "a"})
    typ, rows, offsets = ns.to_ragged_array([feature, feature.geometry(), items[1]])
    assert typ == ns.GeometryType.LINESTRING
    np.testing.assert_array_equal(rows, np.vstack([coords[:2], coords]))
    np.testing.assert_array_equal(offsets[0], [0, 2, 4, 6])


def test_empty_multipolygon_parts_and_invalid_inner_offsets():
    coords = np.array([[0, 0], [1, 0], [1, 1], [0, 0]], dtype=float)
    offsets = ([0, 4], [0, 0, 1, 1], [0, 2, 3, 3])
    typ = ns.GeometryType.MULTIPOLYGON
    items = ns.from_ragged_array(typ, coords, offsets)
    assert items[0].coordinates() == [[], [coords.tolist()]]
    assert items[1].coordinates() == [[]]
    assert items[2].coordinates() == []
    _, actual, indexes = ns.to_ragged_array(items)
    np.testing.assert_array_equal(actual, coords)
    for index, wanted in zip(indexes, offsets):
        np.testing.assert_array_equal(index, wanted)
    for invalid in [
        ([0, 5], [0, 1], [0, 1]),
        ([0, 4], [0, 2], [0, 1]),
        ([0, 4], [0, 1], [0, 2]),
    ]:
        with pytest.raises(ValueError, match="offset"):
            ns.from_ragged_array(typ, coords, invalid)


def test_transform():
    p = ns.box(0, 0, 3, 4)
    assert p.area == 12
    assert ns.transform(p, lambda x: x * 2).area == 48
    assert p.area == 12
    out = ns.transform([p], lambda x, y: (x + 1, y - 2), interleaved=False)
    assert out[0].bounds == (1, -2, 4, 2)
    line = ns.LineString([(0, 0), (1, 2), (3, 4)])
    assert ns.transform_coordseq(line, lambda x: x[::2]).coordinates() == [
        [0, 0],
        [3, 4],
    ]
    assert ns.transform(ns.Point(1, 2, 3), lambda x: x + 1, include_z=True).z == 4


def test_empty():
    pts = ns.empty((2, 2), ns.GeometryType.POINT)
    assert ns.is_empty(pts).all()
    assert pts[0, 0] is not pts[0, 1]
    assert ns.empty(2).tolist() == [None, None]
    with pytest.raises(ValueError):
        ns.from_ragged_array(1, [[1, 2]], ([0, 3],))


@pytest.mark.parametrize(
    "texts",
    [
        ["POINT (1 1)", "LINESTRING (1 2, 2 3)"],
        ["LINEARRING (0 0, 1 0, 0 1, 0 0)"],
        ["GEOMETRYCOLLECTION (POINT (1 2))"],
        [None, None],
    ],
)
def test_incompatible_ragged_types(texts):
    with pytest.raises(ValueError):
        ns.to_ragged_array(ns.from_wkt(texts))


def test_ragged_slice_owns_selected_coordinates():
    coordinates = np.arange(12000, dtype=np.float64).reshape(-1, 3)
    offsets = np.array([3000, 3002], dtype=np.int32)
    selected = ns.from_ragged_array(ns.GeometryType.LINESTRING, coordinates, (offsets,))
    expected = coordinates[3000:3002].copy()
    coordinates.fill(0)
    offsets.fill(0)
    np.testing.assert_array_equal(selected[0].as_numpy(), expected)
