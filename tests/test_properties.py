"""Property handles must not change geometry storage or leak into copies."""

import json

import numpy as np
import pytest

import notshapely as ns


@pytest.mark.parametrize("raw", [False, True])
@pytest.mark.parametrize(
    "make",
    [
        lambda: ns.box(1, 2, 3, 4),
        lambda: ns.Point(1, 2).centroid,
        lambda: ns.LineString(np.array([[1.0, 2], [3, 4]])),
        lambda: ns.Feature(ns.box(1, 2, 3, 4)).geometry(),
        lambda: ns.Point().centroid,
    ],
)
def test_generated_geometry_keeps_fields_after_first_property(make, raw):
    geom = make()
    original = geom.to_dict()
    ns.prepare(geom)
    if raw:
        geom._custom_properties_()["label"] = "survey"
    else:
        assert geom.custom_properties("label", "survey") is geom
    expected = {**original, "label": "survey"}
    assert list(geom.to_dict()) == list(expected)
    assert json.loads(geom.to_json()) == expected
    assert ns.GeoJSON().from_msgpack(geom.to_msgpack()).to_dict() == expected
    assert ns.is_prepared(geom)
    assert geom.copy().coordinates(original["coordinates"]).to_dict() == expected
    del geom._custom_properties_()["label"]
    assert geom.to_dict() == original


def test_custom_properties_replace_atomically_through_view():
    feature = ns.Feature(ns.box(0, 0, 2, 2))
    view = feature.geometry()
    ns.prepare(feature)
    raw = view._custom_properties_()
    view.custom_properties({"a": 1, "b": 2})
    for setter in (view.custom_properties, view._custom_properties_):
        with pytest.raises(ValueError, match="Reserved"):
            setter({"changed": True, "coordinates": []})
        assert raw() == {"a": 1, "b": 2}
    assert view._custom_properties_(ns.ojson({"c": 3})) is view
    assert raw() == {"c": 3}
    assert ns.is_prepared(feature)
    assert feature.area == 4


def test_owned_paths_are_live_and_copies_are_independent():
    value = ns.ojson({"items": [{"count": 1}, {"count": 2}]})
    items = value.get("items")
    last = items[-1]
    clone = value.copy()
    last["count"] = 3
    assert value()["items"][1] == {"count": 3}
    assert clone()["items"][1] == {"count": 2}
    clone["items"][-1] = None
    assert clone()["items"][-1] is None
    assert last() == {"count": 3}
    del items[-1]
    with pytest.raises(IndexError):
        last()
    value["items"] = [{"count": 5}, {"count": 6}]
    assert last() == {"count": 6}
    del value["items"]
    with pytest.raises(KeyError):
        last()
    del value
    assert clone["items"][0]["count"]() == 1


@pytest.mark.parametrize("suffix", ["", ',"properties":null'])
def test_absent_and_null_properties_are_read_only_until_written(suffix):
    obj = json.loads('{"type":"Feature","geometry":null' + suffix + "}")
    feature = ns.Feature().from_json(json.dumps(obj))
    raw = feature._properties_()
    assert feature.properties() is None
    assert feature.properties("missing") is None
    assert feature.properties(("a", "b")) == [None, None]
    assert raw() is None and raw.get("missing", 4) == 4
    assert feature.properties("missing", None) is feature
    assert feature.to_dict() == obj
    raw["first"] = None
    feature.properties("second", 2)
    assert raw() == {"first": None, "second": 2}
    assert list(raw.keys()) == ["first", "second"]


def test_reserved_paths_checked_again_after_feature_replacement():
    feature = ns.Feature(ns.Point(1, 2))
    view = feature.geometry()
    view.custom_properties("geometries", {"label": 1})
    handle = view._custom_properties_()["geometries"]
    feature.geometry(ns.GeometryCollection([ns.Point(0, 0)]))
    with pytest.raises(KeyError):
        handle["label"] = 2
    assert feature.geometry().custom_properties() == {}


def test_value_conversion_can_replace_the_parent():
    feature = ns.Feature(ns.Point(1, 2), {"nested": {"x": 1}})
    nested = feature._properties_()["nested"]

    class Replacement:
        def tolist(self):
            feature.properties({"nested": {"new": True}})
            return [2, 3]

    nested["x"] = Replacement()
    assert feature.properties() == {"nested": {"new": True, "x": [2, 3]}}
    with pytest.raises(TypeError):
        nested["x"] = object()
    assert nested["x"]() == [2, 3]
