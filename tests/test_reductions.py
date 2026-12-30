"""Balanced overlay order, missing values and strided reductions."""

import pytest
import shapely as sh

import notshapely as ns


def pairwise(items, op):
    layer = [item for item in items if item is not None]
    while len(layer) > 1:
        pairs = [op(a, b) for a, b in zip(layer[::2], layer[1::2])]
        if len(layer) % 2:
            pairs.append(layer[-1])
        layer = pairs
    return layer[0] if layer else ns.GeometryCollection()


@pytest.mark.parametrize("op", ["intersection", "union", "symmetric_difference"])
@pytest.mark.parametrize("size", [0, 1, 2, 3, 5, 7, 8, 11, 14, 15, 16, 17, 31, 33])
def test_pairwise_reduction_order(op, size):
    # Pairing and operand order both affect WKB even for equivalent results.
    values = []
    for i in range(size):
        if i % 3 == 0:
            values.append(None)
        x = (i * 5) % 13
        y = (i * 3) % 11
        values.append(ns.box(x, y, x + 15, y + 13))
    expected = pairwise(values, getattr(ns, op))
    actual = getattr(ns, op + "_all")(values)
    assert ns.to_wkb(actual) == ns.to_wkb(expected)


@pytest.mark.parametrize(
    "op", ["intersection_all", "union_all", "symmetric_difference_all"]
)
def test_singleton_reductions_preserve_independent_geometry(op):
    feature = ns.Feature(ns.Point(1, 2, 3))
    result = getattr(ns, op)([None, feature.geometry(), None])
    feature.set_coordinates([[4, 5, 6]])
    assert result.equals_identical(ns.Point(1, 2, 3))
    assert getattr(ns, op)([None, None]).is_empty


@pytest.mark.parametrize("op", ["intersection_all", "union_all"])
def test_reductions_with_missing_and_repeated_points(op):
    text = ["POINT (2 3)", None, "POINT (2 3)", "POINT (4 5)"] * 27
    expected = getattr(sh, op)(sh.from_wkt(text))
    actual = getattr(ns, op)(ns.from_wkt(text))
    assert sh.equals(sh.from_wkb(ns.to_wkb(actual)), expected)


@pytest.mark.parametrize("prepared", [False, True])
@pytest.mark.parametrize("reverse", [False, True])
def test_reduction_keeps_projected_shapes_and_line_contacts(prepared, reverse):
    texts = [
        "LINESTRING (-1 0, 1 2, 2 0, 3 -1, 4 0, 4 2)",
        "POLYGON ((0 0, 0 2, 5 2, 5 0, 0 0))",
    ]
    if reverse:
        texts.reverse()
    actual = ns.from_wkt(texts)
    if prepared:
        ns.prepare(actual)
    expected = sh.intersection_all(sh.from_wkt(texts))
    result = ns.intersection_all([ns.Feature(actual[0]), actual[1]])
    assert sh.equals(sh.from_wkb(ns.to_wkb(result)), expected)
    assert ns.is_prepared(actual).tolist() == [prepared, prepared]
