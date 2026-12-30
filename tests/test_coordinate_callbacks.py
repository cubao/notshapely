"""Test coordinate callbacks on independent WKT inputs and live GeoJSON owners."""

import numpy as np
import pytest
import shapely as sh

import notshapely as ns


@pytest.mark.parametrize("name", ["transform", "transform_coordseq"])
@pytest.mark.parametrize("interleaved", [False, True])
@pytest.mark.parametrize("include_z", [True, False, None])
def test_callback_dimensions_and_shape(name, interleaved, include_z):
    texts = [
        "POINT (1 2)",
        "LINESTRING Z (0 2 4, 1 3 5)",
        None,
        "POLYGON ((0 0, 2 0, 2 2, 0 0))",
        "POINT Z EMPTY",
        "LINESTRING EMPTY",
    ]

    def run(lib):
        shapes = lib.from_wkt(texts).reshape(2, 3)[:, ::-1]
        seen = []

        def shift(*args):
            data = args[0] if interleaved else np.column_stack(args)
            seen.append(data.shape)
            moved = np.nan_to_num(data) + data.shape[1]
            return moved if interleaved else tuple(moved.T)

        result = getattr(lib, name)(
            shapes, shift, include_z=include_z, interleaved=interleaved
        )
        assert result.shape == shapes.shape
        return result, seen

    actual, calls = run(ns)
    if not hasattr(sh, "transform_coordseq"):
        # The Python 3.9 job uses Shapely 2.0. It lacks per-sequence
        # callbacks, interleaved=False and per-geometry Z inference.
        source = sh.from_wkt(texts).reshape(2, 3)[:, ::-1]
        per_sequence = name == "transform_coordseq"
        xy = 3 if include_z else 2
        xyz = 2 if include_z is False else 3
        if per_sequence:
            assert calls == [(2, xyz), (1, xy), (4, xy)]
        else:
            assert calls == ([(2, 3), (5, 2)] if include_z is None else [(7, xy)])
        for value, original in zip(actual.flat, source.flat):
            if original is None:
                assert value is None
                continue
            dim = int(sh.get_coordinate_dimension(original))
            columns = xyz if dim == 3 else xy
            output_dim = columns if per_sequence else min(dim, columns)
            assert value.geom_type == original.geom_type
            assert ns.get_coordinate_dimension(value) == output_dim
            coords = sh.get_coordinates(original, include_z=output_dim == 3)
            np.testing.assert_equal(
                ns.get_coordinates(value, include_z=output_dim == 3),
                np.nan_to_num(coords) + columns,
            )
        return
    expected, ref_calls = run(sh)
    assert calls == ref_calls
    for value, ref in zip(actual.flat, expected.flat):
        if ref is None:
            assert value is None
            continue
        assert value.geom_type == ref.geom_type
        assert ns.get_coordinate_dimension(value) == sh.get_coordinate_dimension(ref)
        np.testing.assert_equal(
            ns.get_coordinates(value, True), sh.get_coordinates(ref, include_z=True)
        )


@pytest.mark.parametrize("name", ["transform", "transform_coordseq"])
def test_scalar_array_is_not_unwrapped(name):
    inputs = ns.empty(())
    inputs[()] = ns.Point(1, 2)
    result = getattr(ns, name)(inputs, lambda a: a + 2)
    assert isinstance(result, np.ndarray) and result.shape == ()
    assert result.item().coordinates() == [3, 4]
    assert inputs.item().coordinates() == [1, 2]


@pytest.mark.parametrize("name", ["transform", "transform_coordseq"])
def test_callback_reads_independent_geometry_snapshots(name):
    feature = ns.Feature(ns.Point(10, 20), {"a": 1})
    shapes = ns.empty(2)
    shapes[0], shapes[1] = ns.Point(1, 2), feature.geometry()

    def shift(a):
        # The callback can replace an array slot and the source of a live view.
        feature.geometry(ns.Point(40, 50))
        shapes[0] = ns.Point(5, 6)
        return a + 1

    result = getattr(ns, name)(shapes, shift)
    assert [item.coordinates() for item in result] == [[2, 3], [11, 21]]
    assert shapes[0].coordinates() == [5, 6]
    assert shapes[1].coordinates() == [40, 50]


def test_coordseq_retains_feature_structure_and_recloses_rings():
    text = "POLYGON ((0 0, 4 0, 4 4, 0 4, 0 0), (1 1, 1 2, 2 2, 1 1))"
    feature = ns.Feature(ns.from_wkt(text), {"lot": 2}).id("two")
    collection = ns.FeatureCollection([feature, ns.Feature()])
    original = collection.to_dict()
    result = ns.transform_coordseq(collection, lambda a: a[:-1] + 5)
    polygon = sh.from_wkt(text)
    if hasattr(sh, "transform_coordseq"):
        expected = sh.get_coordinates(
            sh.transform_coordseq(polygon, lambda a: a[:-1] + 5)
        )
    else:
        # Removing the closing row and closing again preserves the ring.
        expected = sh.get_coordinates(polygon) + 5
    assert isinstance(result, ns.FeatureCollection) and len(result) == 2
    assert result[0].properties() == feature.properties() and result[0].id() == "two"
    assert result[1].geometry() is None
    np.testing.assert_equal(ns.get_coordinates(result[0]), expected)
    assert collection.to_dict() == original


@pytest.mark.parametrize(
    "text", ["LINEARRING (0 0, 1 0, 0 1, 0 0)", "LINESTRING (0 0, 1 1)"]
)
def test_coordseq_rejects_single_vertex_and_accepts_empty(text):
    shape = ns.from_wkt(text)
    with pytest.raises(ValueError):
        ns.transform_coordseq(shape, lambda a: a[:1])
    assert ns.transform_coordseq(shape, lambda a: a[:0]).is_empty
    assert not shape.is_empty


@pytest.mark.parametrize("name", ["transform", "transform_coordseq"])
def test_callback_failure_leaves_prepared_sources_untouched(name):
    polygon = ns.box(0, 0, 3, 4)
    ns.prepare(polygon)
    inputs = ns.empty(2)
    inputs[:] = [polygon, polygon]
    expected = polygon.as_numpy()

    def fail(*args):
        args[0][0, 0] = 3
        raise RuntimeError("stop")

    with pytest.raises(RuntimeError, match="stop"):
        getattr(ns, name)(inputs, fail)
    assert ns.is_prepared(polygon) and polygon.area == 12
    assert inputs[0] is inputs[1] is polygon
    np.testing.assert_equal(polygon.as_numpy(), expected)


def test_coordseq_empty_shell_and_holes():
    shape = ns.from_wkt("POLYGON ((0 0, 4 0, 4 4, 0 4, 0 0), (1 1, 1 2, 2 2, 1 1))")
    emptied = ns.transform_coordseq(shape, lambda a: a[:0])
    assert emptied.is_empty and emptied.coordinates() == []
    with pytest.raises(ValueError, match="shell"):
        ns.transform_coordseq(shape, lambda a: a[:0] if len(a) == 5 else a)
    assert shape.area == 15.5


@pytest.mark.parametrize("name", ["transform", "transform_coordseq"])
def test_callback_dimension_errors_and_no_input(name):
    op = getattr(ns, name)
    with pytest.raises(ValueError, match="dimension|shape"):
        op(ns.Point(1, 2, 3), lambda a: a[:, :2], include_z=True)
    assert op([], lambda a: a).shape == (0,)
    assert op(None, lambda a: a) is None


@pytest.mark.parametrize("text", ["POINT (1 2)", "POLYGON ((0 0, 2 0, 2 2, 0 0))"])
def test_coordseq_padding_survives_binary_roundtrip(text):
    source = ns.from_wkt(text)
    moved = ns.transform_coordseq(source, lambda a: a + 2, include_z=True)
    # Missing heights cannot be encoded as a Geobuf integer.
    assert not moved.has_z
    rebuilt = ns.GeoJSON().from_geobuf(moved.to_geobuf())
    np.testing.assert_equal(ns.get_coordinates(rebuilt), ns.get_coordinates(source) + 2)
    raised = ns.transform_coordseq(
        source, lambda a: np.nan_to_num(a, nan=10), include_z=True
    )
    assert raised.has_z
    np.testing.assert_equal(raised.as_numpy()[:, 2], 10)
