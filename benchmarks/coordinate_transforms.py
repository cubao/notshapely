"""Verify and time conversions against the wheels in make benchmark_transforms."""

from statistics import median
from timeit import Timer

import fast_crossing as fc
from mpmath import mp
import numpy as np
import pybind11_coordtransform as ct

import notshapely as ns
from notshapely import extras as tf


def reference(lon, lat):
    # Direct trigonometric evaluation of the public approximation, independent
    # of the multiple-angle identities and the inverse in the C++ kernel.
    lon, lat = mp.mpf(float(lon)), mp.mpf(float(lat))
    x, y = lon - 105, lat - 35
    e2 = mp.mpf("0.00669342162296594323")
    w = 1 - e2 * mp.sinpi(lat / 180) ** 2
    east_scale = 6378245 * mp.cospi(lat / 180) * mp.pi / (mp.sqrt(w) * 180)
    north_scale = 6378245 * (1 - e2) * mp.pi / (w * mp.sqrt(w) * 180)
    shared = 40 * (mp.sinpi(6 * x) + mp.sinpi(2 * x)) / 3

    def wave(t, c):
        return (
            40 * (mp.sinpi(t) + 2 * mp.sinpi(t / 3))
            + 2 * c * (mp.sinpi(t / 12) + 2 * mp.sinpi(t / 30))
        ) / 3

    east = 300 + x + 2 * y + (x * x + x * y + mp.sqrt(abs(x))) / 10
    north = -100 + 2 * x + 3 * y + (2 * y * y + x * y + 2 * mp.sqrt(abs(x))) / 10
    return (
        float(lon + (east + shared + wave(x, 150)) / east_scale),
        float(lat + (north + shared + wave(y, 160)) / north_scale),
    )


def accuracy(xy):
    samples = np.vstack(
        [
            [116.397128, 39.916527],
            [121.473701, 31.230401],
            [114.057868, 22.543099],
            [105, 30],
            [0, 0],
            [-123.45, 45.678],
            [139.6917, 35.6895],
            [73.66, 3.86],
            [135.05, 53.55],
            [113.5, 23.5],
            [106.551556, 29.563009],
            [116.481499, 39.990475],
            xy[:4096],
        ]
    )
    with mp.workdps(80):
        expected = np.array([reference(*p) for p in samples])
    inside = np.all((samples >= [73.66, 3.86]) & (samples <= [135.05, 53.55]), axis=1)
    for lib, actual in [
        ("pybind11_coordtransform", ct.wgs84_to_gcj02_Nx2(samples, False)),
        ("notshapely", tf.wgs84_to_gcj02(samples)),
    ]:
        np.testing.assert_allclose(actual, expected, rtol=0, atol=5e-14)
        diff = abs(actual - expected)
        ulps = diff[inside] / np.spacing(expected[inside])
        print(
            f"{lib} forward max absolute error (degrees): {diff.max():.5g}, "
            f"max ULP in sampling rectangle: {ulps.max():.0f}"
        )

    # Supply identical GCJ-02 inputs. Convert small residuals into local metres
    # at each sample's latitude. These are numerical errors, not survey errors.
    gcj = ct.wgs84_to_gcj02_Nx2(xy, False)
    phi = np.deg2rad(xy[:, 1])
    f = 1 / 298.257223563
    e2 = f * (2 - f)
    w = 1 / np.sqrt(1 - e2 * np.sin(phi) ** 2)
    scale = np.deg2rad(6378137) * np.column_stack([w * np.cos(phi), w**3 * (1 - e2)])
    for lib, restored in [
        ("pybind11_coordtransform", ct.gcj02_to_wgs84_Nx2(gcj, False)),
        ("notshapely", tf.gcj02_to_wgs84(gcj)),
    ]:
        diff = restored - xy
        errors = np.linalg.norm(diff * scale, axis=1)
        print(
            lib,
            "inverse p50/p95/max (m)",
            np.quantile(errors, [0.5, 0.95, 1]),
            "max (degrees)",
            abs(diff).max(),
        )
    np.testing.assert_allclose(tf.gcj02_to_wgs84(gcj), xy, atol=5e-12, rtol=0)
    np.testing.assert_allclose(
        tf.wgs84_to_gcj02(tf.gcj02_to_wgs84(xy)), xy, atol=5e-12, rtol=0
    )


def measure(fn):
    timer = Timer(fn)
    count = max(1, min(5000, int(0.005 / max(timer.timeit(1), 1e-9))))
    return median(timer.repeat(7, count)) * 1e6 / count


def benchmark(xy):
    size = len(xy)
    gcj = ct.wgs84_to_gcj02_Nx2(xy, False)
    anchor = np.array([121.5, 31.2, 45.25])
    enu = np.random.default_rng(20261219).normal(size=(size, 3)) * [1000, 1000, 100]
    lla = fc.tf.enu2lla(enu, anchor_lla=anchor, cheap_ruler=True)
    np.testing.assert_allclose(tf.lla2enu_cheap(lla, anchor), enu, atol=2e-9, rtol=0)
    np.testing.assert_allclose(tf.enu2lla_cheap(enu, anchor), lla, atol=1e-12, rtol=0)
    for label, ours, other in [
        (
            "lla2enu_cheap",
            lambda: tf.lla2enu_cheap(lla, anchor),
            lambda: fc.tf.lla2enu(lla, anchor_lla=anchor, cheap_ruler=True),
        ),
        (
            "enu2lla_cheap",
            lambda: tf.enu2lla_cheap(enu, anchor),
            lambda: fc.tf.enu2lla(enu, anchor_lla=anchor, cheap_ruler=True),
        ),
        (
            "wgs84_to_gcj02",
            lambda: tf.wgs84_to_gcj02(xy),
            lambda: ct.wgs84_to_gcj02_Nx2(xy, False),
        ),
        (
            "gcj02_to_wgs84",
            lambda: tf.gcj02_to_wgs84(gcj),
            lambda: ct.gcj02_to_wgs84_Nx2(gcj, False),
        ),
    ]:
        print(f"{label},{size},{measure(ours):.4f},{measure(other):.4f}")
    fc_geo = ns.FeatureCollection([ns.Feature(ns.LineString(lla))])

    def roundtrip():
        fc_geo.lla2enu_cheap(anchor).enu2lla_cheap(anchor)

    elapsed = measure(roundtrip)
    np.testing.assert_allclose(fc_geo.as_numpy(), lla, atol=1e-10, rtol=0)
    print(f"FeatureCollection.lla_enu_roundtrip,{size},{elapsed:.4f},")


if __name__ == "__main__":
    print("fast-crossing", fc.__version__, "pybind11-coordtransform", ct.__version__)
    xy = np.random.default_rng(20261219).uniform(
        [73.66, 3.86], [135.05, 53.55], (100000, 2)
    )
    accuracy(xy)
    print("operation,size,notshapely_us,reference_us")
    for n in (16, 1024, 100000):
        benchmark(xy[:n])
