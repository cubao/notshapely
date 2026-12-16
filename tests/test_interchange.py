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
    assert ns.to_wkt(g) == sh.to_wkt(ref)
    assert sh.from_wkt(g.wkt).equals(ref)
    assert ns.from_wkb(ref.wkb).to_dict() == g.to_dict()
    assert ns.from_wkb(g.wkb_hex).to_dict() == g.to_dict()
    assert ns.from_geojson(sh.to_geojson(ref)).to_dict() == g.to_dict()
    assert sh.from_geojson(ns.to_geojson(ns.Feature(g))).equals(ref)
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
