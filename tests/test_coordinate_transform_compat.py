"""Reference wheels are optional. Run make benchmark_transforms to install them."""

import numpy as np
import pytest

from notshapely import extras as tf


@pytest.mark.parametrize("latitude", [-79.5, -36, 0, 31.2, 66.5, 85])
def test_fast_crossing_cheap_ruler(latitude):
    ref = pytest.importorskip("fast_crossing").tf
    anchor = np.array([121.4, latitude, 123.5])
    rng = np.random.default_rng(1919)
    xyz = rng.normal(size=(1024, 3)) * [0.005, 0.005, 200] + anchor
    for base in [None, anchor]:
        enu = tf.lla2enu_cheap(xyz, anchor_lla=base)
        expected = ref.lla2enu(xyz, anchor_lla=base, cheap_ruler=True)
        np.testing.assert_allclose(enu, expected, atol=1e-9, rtol=0)
        start = xyz[0] if base is None else base
        np.testing.assert_allclose(
            tf.enu2lla_cheap(expected, start), xyz, atol=1e-12, rtol=0
        )
        np.testing.assert_allclose(
            ref.enu2lla(enu, anchor_lla=start, cheap_ruler=True),
            xyz,
            atol=1e-12,
            rtol=0,
        )


@pytest.mark.parametrize("dim", [2, 3])
def test_coordtransform_both_directions(dim):
    ref = pytest.importorskip("pybind11_coordtransform")
    forward = getattr(ref, f"wgs84_to_gcj02_Nx{dim}")
    inverse = getattr(ref, f"gcj02_to_wgs84_Nx{dim}")
    xyz = np.random.default_rng(20261219).uniform(
        [73.66, 3.86, -50], [135.05, 53.55, 500], (4096, 3)
    )
    xyz[0, :2] = [0, 0]
    xyz[1, :2] = [121.473701, 31.230401]
    pts = np.ascontiguousarray(xyz[:, :dim])
    gcj = forward(pts, False)
    np.testing.assert_allclose(tf.wgs84_to_gcj02(pts), gcj, rtol=0, atol=5e-14)
    ours = tf.gcj02_to_wgs84(gcj)
    np.testing.assert_allclose(ours, pts, rtol=0, atol=5e-12)
    np.testing.assert_allclose(forward(ours, False), gcj, rtol=0, atol=5e-12)
    # The reference inverse subtracts the offset only once.
    assert np.max(abs(inverse(gcj, False) - pts)) > 1e-5
