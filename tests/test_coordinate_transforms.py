import numpy as np
import pytest

import notshapely as ns
from notshapely import extras as tf


ANCHOR = [121.5, 31.2, 14.2]
LLA = np.array([ANCHOR, [121.505, 31.223, 84.5], [121.4123, 31.302, -25.7]])
ENU = np.array(
    [
        [0, 0, 0],
        [476.5217856370846, 2550.076885811049, 70.3],
        [-8358.192120081885, 11309.036624031798, -39.9],
    ]
)


def test_cheap_ruler_axes_and_anchor():
    for anchor in [
        None,
        ANCHOR,
        np.array(ANCHOR),
        LLA[:1],
        LLA[:1].T,
        ns.Point(*ANCHOR),
    ]:
        np.testing.assert_allclose(
            tf.lla2enu_cheap(LLA, anchor_lla=anchor), ENU, atol=1e-10, rtol=0
        )
    np.testing.assert_allclose(tf.enu2lla_cheap(ENU, ANCHOR), LLA, atol=1e-13, rtol=0)
    np.testing.assert_allclose(
        tf.lla2enu_cheap([1, 1], [0, 0]), [111319.49079327357, 110574.27582159435]
    )
    np.testing.assert_array_equal(tf.enu2lla_cheap([0, 0], ANCHOR), ANCHOR[:2])
    np.testing.assert_array_equal(tf.lla2enu_cheap(ANCHOR, ANCHOR[:2]), [0, 0, 14.2])
    assert ns.Point(*ANCHOR).lla2enu_cheap().coordinates() == [0, 0, 0]


@pytest.mark.parametrize(
    "wgs,gcj",
    [
        # Values evaluated independently with 80 decimal digits.
        ((116.397128, 39.916527), (116.40337249402477, 39.91793074924595)),
        ((121.473701, 31.230401), (121.47822405610395, 31.22845873531509)),
        ((114.057868, 22.543099), (114.06298196110272, 22.540381757783795)),
        ((105, 30), (105.00300555813327, 29.997324375217286)),
        ((0, 0), (0.015498497079753534, 0.0027284583222547992)),
        ((-123.45, 45.678), (-123.38289825881161, 45.67309883586084)),
        ((139.6917, 35.6895), (139.69586605310698, 35.689787802497065)),
        ((135.05, 53.55), (135.05952103770557, 53.552490668163074)),
    ],
)
def test_gcj_reference_points(wgs, gcj):
    np.testing.assert_allclose(tf.wgs84_to_gcj02(*wgs), gcj, rtol=0, atol=4e-14)
    np.testing.assert_allclose(tf.gcj02_to_wgs84(*gcj), wgs, rtol=0, atol=5e-12)
    p = ns.Point(*wgs, -7.25)
    assert p.wgs84_to_gcj02() is p and p.z == -7.25
    np.testing.assert_allclose(p.coordinates()[:2], gcj, rtol=0, atol=4e-14)
    assert p.gcj02_to_wgs84() is p and p.z == -7.25
    np.testing.assert_allclose(p.coordinates()[:2], wgs, rtol=0, atol=5e-12)


def test_gcj_roundtrip_and_no_regional_switch():
    rng = np.random.default_rng(20261219)
    a = rng.uniform([-180, -80, -500], [180, 80, 8000], (4096, 3))
    a[:4] = [[0, 0, 0], [121.5, 31.2, 0], [73.66, 3.86, 100], [105, 35, 1]]
    for forward, inverse in [
        (tf.wgs84_to_gcj02, tf.gcj02_to_wgs84),
        (tf.gcj02_to_wgs84, tf.wgs84_to_gcj02),
    ]:
        transformed = forward(a)
        assert np.all(np.any(transformed[:, :2] != a[:, :2], axis=1))
        np.testing.assert_array_equal(transformed, forward(a[::-1])[::-1])
        np.testing.assert_array_equal(transformed[:, 2], a[:, 2])
        np.testing.assert_allclose(inverse(transformed), a, rtol=0, atol=5e-12)
        with pytest.raises(TypeError):
            forward(a, check_out_of_china=True)


def test_inverse_near_singularities():
    # Several longitudes can give the same output at extreme latitudes.
    # Verify the forward residual of the returned solution.
    delta = np.geomspace(1e-14, 1e-3, 128)
    lon = 105 + np.r_[0, delta, -delta]
    for lat in (0, 35, 53.5, 80, 89.5):
        pts = np.column_stack([lon, np.full_like(lon, lat)])
        gcj = tf.wgs84_to_gcj02(pts)
        restored = tf.gcj02_to_wgs84(gcj)
        np.testing.assert_allclose(tf.wgs84_to_gcj02(restored), gcj, atol=2e-12, rtol=0)
        if lat <= 53.5:
            np.testing.assert_allclose(restored, pts, atol=5e-12, rtol=0)
    gcj = tf.wgs84_to_gcj02([[120, 89.9], [-157.61025695, 89.8513329]])
    np.testing.assert_allclose(
        tf.wgs84_to_gcj02(tf.gcj02_to_wgs84(gcj)), gcj, atol=2e-12, rtol=0
    )


@pytest.mark.parametrize(
    "fn,args",
    [
        (tf.lla2enu_cheap, (ANCHOR,)),
        (tf.enu2lla_cheap, (ANCHOR,)),
        (tf.wgs84_to_gcj02, ()),
        (tf.gcj02_to_wgs84, ()),
    ],
)
def test_array_layout_and_validation(fn, args):
    for dim in [2, 3]:
        for shape in [(0, dim), (3, 0, dim), (dim,), (2, 4, dim)]:
            a = np.zeros(shape, dtype=np.int32)
            out = fn(a, *args)
            assert out.shape == shape and out.dtype == np.float64
        a = LLA[:, :dim]
        expected = fn(a.tolist(), *args)
        raw = np.empty(a.nbytes + 1, dtype=np.uint8)
        unaligned = np.ndarray(a.shape, dtype="d", buffer=raw, offset=1)
        unaligned[...] = a
        for arr in [a, a.astype(">f8"), np.asfortranarray(a), unaligned]:
            v = arr[::-1].view()
            v.flags.writeable = False
            out = fn(v, *args)
            assert out.flags.c_contiguous and not np.shares_memory(v, out)
            np.testing.assert_array_equal(out[::-1], expected)
            np.testing.assert_array_equal(v[::-1], a)
    for bad in [0, [1], [1, 2, 3, 4], [[1, 2], [3]], [1, np.nan], [1, 2, np.inf]]:
        with pytest.raises((ValueError, TypeError)):
            fn(bad, *args)


def collection():
    g = ns.GeometryCollection(
        [
            ns.Point(*ANCHOR),
            ns.LineString(LLA[1:, :2]),
            ns.MultiPolygon([ns.box(121.49, 31.1, 121.6, 31.3)]),
            ns.Point(),
        ]
    ).custom_properties({"origin": "GPS"})
    return ns.FeatureCollection(
        [
            ns.Feature(),
            ns.Feature(g, {"b": 2, "a": 1}).id("nested"),
            ns.Feature(ns.Point(*LLA[1])).id(23),
        ]
    ).custom_properties({"data": "survey"})


@pytest.mark.parametrize("level", ["collection", "feature", "geometry"])
@pytest.mark.parametrize(
    "forward,back,args",
    [
        ("lla2enu_cheap", "enu2lla_cheap", (ANCHOR,)),
        ("wgs84_to_gcj02", "gcj02_to_wgs84", ()),
    ],
)
def test_fluent_and_copy_transforms(level, forward, back, args):
    fc = collection()
    obj = {"collection": fc, "feature": fc[1], "geometry": fc[1].geometry()}[level]
    snapshot = obj.as_numpy()
    text = obj.to_json()
    transformed = getattr(tf, forward)(obj)
    assert type(transformed) is type(obj) and transformed is not obj
    assert obj.to_json() == text
    assert getattr(obj, forward)() is obj
    assert obj.to_json() == transformed.to_json()
    assert (
        getattr(tf, back)(obj, *args).to_json() == getattr(obj, back)(*args).to_json()
    )
    np.testing.assert_allclose(obj.as_numpy(), snapshot, rtol=0, atol=5e-12)
    assert obj.custom_properties() == ns.GeoJSON().from_json(text).custom_properties()
    if level == "collection":
        assert obj[0].geometry() is None
        assert obj[1].id() == "nested" and list(obj[1].properties()) == ["b", "a"]
        assert obj[2].id() == 23
        geom = transformed[1].geometry()
        assert geom.custom_properties() == {"origin": "GPS"}
        assert geom[0].has_z and not geom[1].has_z and not geom[2].has_z
        assert geom[3].is_empty
        if args:
            np.testing.assert_array_equal(geom[0].coordinates(), [0, 0, 0])
            np.testing.assert_allclose(
                geom[1].as_numpy()[:, :2], ENU[1:, :2], atol=1e-10, rtol=0
            )
            np.testing.assert_allclose(
                transformed[2].as_numpy()[0], ENU[1], atol=1e-10, rtol=0
            )


def test_cache_invalidation_and_atomicity():
    feature = ns.Feature(ns.box(121, 30, 122, 31))
    ns.prepare(feature)
    old = feature.geometry()
    assert feature.area == 1
    assert feature.lla2enu_cheap([121, 30]) is feature
    assert not ns.is_prepared(feature) and feature.area > 1e9
    assert old.bounds == (121, 30, 122, 31) and old.area == 1
    invalid = ns.FeatureCollection(
        [ns.Feature(ns.Point(10, 30)), ns.Feature(ns.Point(2, 90))]
    )
    before = invalid.to_json()
    for fn in [invalid.wgs84_to_gcj02, invalid.gcj02_to_wgs84]:
        with pytest.raises(ValueError):
            fn()
        assert invalid.to_json() == before
    for anchor in [[], [1], [1, 2, 3, 4], [0, 90], [0, -90], [np.inf, 0], ns.Point()]:
        with pytest.raises(ValueError):
            invalid.enu2lla_cheap(anchor)
        assert invalid.to_json() == before
    with pytest.raises(TypeError):
        invalid.enu2lla_cheap()
    for obj in [
        ns.GeoJSON(),
        ns.Geometry(),
        ns.Point(),
        ns.LineString(),
        ns.GeometryCollection(),
        ns.Feature(),
        ns.FeatureCollection(),
    ]:
        before = obj.to_json()
        for copy in [
            tf.lla2enu_cheap(obj),
            tf.enu2lla_cheap(obj, ANCHOR),
            tf.wgs84_to_gcj02(obj),
            tf.gcj02_to_wgs84(obj),
        ]:
            assert type(copy) is type(obj) and copy is not obj
            assert copy.to_json() == before
        assert (
            obj.lla2enu_cheap().enu2lla_cheap(ANCHOR).wgs84_to_gcj02().gcj02_to_wgs84()
            is obj
        )
        assert obj.to_json() == before
