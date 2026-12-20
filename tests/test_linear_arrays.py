"""Linear operations on scalar, strided and broadcast inputs."""

import numpy as np
import pytest
import shapely as sh

import notshapely as ns


LINES = [
    "LINESTRING (0 0, 3 4, 6 4)",
    "LINESTRING Z (0 0 1, 0 0 2, 2 0 3, 2 0 4)",
    "LINEARRING (0 0, 2 0, 2 2, 0 0)",
    "MULTILINESTRING ((0 0, 1 0), (5 0, 10 0))",
    "LINESTRING EMPTY",
    None,
]


def compare(actual, expected):
    assert actual.dtype == expected.dtype == object
    assert actual.shape == expected.shape
    for a, b in zip(actual.flat, expected.flat):
        if b is None:
            assert a is None
            continue
        assert a.geom_type == b.geom_type
        assert a.is_empty == b.is_empty
        np.testing.assert_allclose(
            ns.get_coordinates(a, include_z=True),
            sh.get_coordinates(b, include_z=True),
            atol=1e-12,
        )


@pytest.mark.parametrize("normalized", [False, True])
def test_interpolation_and_projection(normalized):
    distances = np.array([np.nan, -20, -0.25, 0, 0.5, 1, 1.5, 2, 20])[::-1]
    lines = ns.from_wkt(LINES)[:, None]
    refs = sh.from_wkt(LINES)[:, None]
    lines[0, 0] = ns.Feature(lines[0, 0], {"id": 1})
    opts = dict(normalized=normalized)
    compare(
        ns.line_interpolate_point(lines, distances, **opts),
        sh.line_interpolate_point(refs, distances, **opts),
    )
    points = ["POINT (1 1)", None, "POINT EMPTY", "POINT (7 0)"]
    probes = ns.from_wkt(points)[::-1]
    targets = sh.from_wkt(points)[::-1]
    probes[-1] = ns.Feature(probes[-1])
    expected = sh.line_locate_point(refs, targets, **opts)
    result = ns.line_locate_point(lines, probes, **opts)
    assert result.dtype == np.float64
    np.testing.assert_allclose(result, expected, atol=1e-12)
    for method in ["project", "line_locate_point"]:
        np.testing.assert_allclose(
            getattr(lines[0, 0], method)(probes, **opts), expected[0]
        )
    for method in ["interpolate", "line_interpolate_point"]:
        compare(
            getattr(lines[0, 0], method)(distances, **opts),
            sh.line_interpolate_point(refs[0, 0], distances, **opts),
        )


def test_collection_components():
    text = "GEOMETRYCOLLECTION (LINESTRING (0 0, 1 0), LINESTRING (5 0, 8 0))"
    line, ref = ns.from_wkt(text), sh.from_wkt(text)
    offsets = [0, 1, 1.25, -1, 4]
    compare(line.interpolate(offsets), sh.line_interpolate_point(ref, offsets))
    points = ["POINT (2 0)", "POINT (6 1)"]
    np.testing.assert_allclose(
        line.project(ns.from_wkt(points)),
        sh.line_locate_point(ref, sh.from_wkt(points)),
    )
    for text in [
        "GEOMETRYCOLLECTION EMPTY",
        "GEOMETRYCOLLECTION (LINESTRING EMPTY, POINT (2 0))",
    ]:
        assert ns.line_interpolate_point(ns.from_wkt(text), 1).is_empty


def test_linear_scalar_missing_and_output():
    line = ns.LineString([[0, 0], [1, 0], [1, 3]])
    assert ns.line_interpolate_point(line, 0.5, normalized=True).coords[0] == (1, 1)
    one = line.interpolate(np.array([0.5]), normalized=True)
    assert one.shape == (1,) and one[0].coords[0] == (1, 1)
    scalar_out = np.empty((), dtype=object)
    assert line.interpolate(2.0, out=scalar_out) is scalar_out
    assert scalar_out.item().coords[0] == (1, 1)
    assert ns.line_interpolate_point(None, 0.5) is None
    assert ns.line_interpolate_point(line, np.nan) is None
    assert np.isnan(ns.line_locate_point(None, ns.Point(1, 2)))
    assert np.isnan(line.project(None))
    for shape in [(), (2, 3), (0, 2)]:
        out = np.empty(shape, dtype=object)
        data = np.full(shape, 2, dtype=np.int16)
        assert ns.line_interpolate_point(line, data, out=out) is out
        for point in out.flat:
            assert point.coordinates() == [1, 1]
        dist = np.empty(shape)
        assert ns.line_locate_point(line, out, out=dist) is dist
        np.testing.assert_array_equal(dist, data)
    alias = ns.from_wkt([LINES[0], LINES[0]])
    assert ns.line_interpolate_point(alias, [0, 5], out=alias[::-1]) is not None
    assert alias[0].coordinates() == [3, 4] and alias[1].coordinates() == [0, 0]
    with pytest.raises(ValueError):
        ns.line_interpolate_point([line, line], [1, 2, 3])


@pytest.mark.parametrize("name", ["segmentize", "simplify", "remove_repeated_points"])
def test_constructive_parameter_arrays(name):
    text = ["LINESTRING (0 0, 0 0, 3 0, 3 4, 3 4.1)", "LINESTRING EMPTY", None]
    actual, expected = getattr(ns, name), getattr(sh, name)
    lines, refs = ns.from_wkt(text), sh.from_wkt(text)
    limits = np.array([0.25, 1.5, np.nan], dtype=">f4")[::-1]
    compare(actual(lines[:, None], limits), expected(refs[:, None], limits))
    compare(actual(lines, 1.5), expected(refs, 1.5))
    assert actual(None, 1.5) is None and actual(lines[0], np.nan) is None
    if name != "remove_repeated_points":
        compare(getattr(lines[0], name)(limits), expected(refs[0], limits))
    assert actual(lines[0], np.empty((2, 0))).shape == (2, 0)


def test_merge_and_independent_results():
    text = ["MULTILINESTRING ((0 0, 1 0), (1 0, 2 0))", LINES[0], None]
    for directed in [True, False]:
        compare(
            ns.line_merge(ns.from_wkt(text), directed=directed),
            sh.line_merge(sh.from_wkt(text), directed=directed),
        )
    line = ns.LineString([[0, 0], [5, 0]])
    out = line.segmentize(max_segment_length=[2, 2])
    out[0].coordinates([])
    assert out[1].length == line.length == 5
    assert len(line.coords) == 2 and len(out[1].coords) == 4
    with pytest.raises(ValueError):
        ns.segmentize(line, [1, 0])
    assert ns.line_merge(None) is None


def test_long_line_arrays_after_edit():
    data = np.column_stack([np.arange(1025), np.zeros(1025)])
    line = ns.Feature(ns.LineString(data))
    probes = ns.points(data[::8] + [0, 3])
    for delta in [0, 10]:
        line.set_coordinates(data + [delta, 0])
        offsets = line.project(probes)
        np.testing.assert_allclose(offsets, np.maximum(0, data[::8, 0] - delta))
        foot = line.interpolate(offsets)
        np.testing.assert_allclose(ns.get_coordinates(foot)[:, 0], offsets + delta)
