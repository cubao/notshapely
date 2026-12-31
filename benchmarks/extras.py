"""Time point-in-polygon and spatial queries with fixed random inputs."""

import csv
import sys
from statistics import median
from timeit import repeat

import numpy as np
import shapely as sh

import notshapely as ns


def measure(name, fn, size, units=1, number=10, lib=ns):
    elapsed = median(repeat(fn, number=number, repeat=7))
    writer.writerow(
        [name, size, lib.__name__, round(elapsed * 1e6 / (units * number), 4)]
    )


def main():
    rng = np.random.default_rng(42)
    theta = np.linspace(0, 2 * np.pi, 4096, endpoint=False)
    ring = np.column_stack((np.cos(theta), np.sin(theta))).tolist()
    wkt = sh.to_wkt(sh.Polygon(ring), rounding_precision=-1)
    poly = ns.from_wkt(wkt)
    oracle = sh.from_wkt(wkt)
    points = rng.uniform(-1.2, 1.2, (10000, 2))
    x, y = points.T
    np.testing.assert_equal(ns.contains_xy(poly, x, y), sh.contains_xy(oracle, x, y))

    def cold():
        ns.destroy_prepared(poly)
        ns.contains_xy(poly, 0.0, 0.0)

    measure("contains_xy.reset + first", cold, len(ring))
    measure("contains_xy.per_point", lambda: ns.contains_xy(poly, x, y), len(x), len(x))
    measure(
        "contains_xy.per_point",
        lambda: sh.contains_xy(oracle, x, y),
        len(x),
        len(x),
        lib=sh,
    )
    expected = sh.contains_xy(oracle, x, y)
    probes = sh.to_wkt(sh.points(points), rounding_precision=-1)
    radii = np.linspace(0.0, 1.7, 256, dtype=np.float32)[::-1]
    origin = "POINT (0 0)"
    nearby = sh.dwithin(sh.from_wkt(probes[:256])[:, None], sh.from_wkt(origin), radii)
    for lib, region in ((ns, poly), (sh, oracle)):
        sites = lib.from_wkt(probes)
        repeated = np.broadcast_to(region, sites.shape)
        np.testing.assert_equal(lib.contains_xy(region, points), expected)
        np.testing.assert_equal(lib.within(sites, repeated), expected)
        measure(
            "contains_xy.interleaved",
            lambda: lib.contains_xy(region, points),
            len(points),
            len(points),
            lib=lib,
        )
        measure(
            "contains.points",
            lambda: lib.contains(region, sites),
            len(points),
            len(points),
            lib=lib,
        )
        measure(
            "within.broadcast",
            lambda: lib.within(sites, repeated),
            len(points),
            len(points),
            lib=lib,
        )
        column, center = sites[:256, None], lib.from_wkt(origin)
        np.testing.assert_equal(lib.dwithin(column, center, radii), nearby)
        measure(
            "dwithin.broadcast",
            lambda: lib.dwithin(column, center, radii),
            nearby.size,
            nearby.size,
            number=2,
            lib=lib,
        )
    rows = points.tolist()
    queries = [(a, b, a + 0.05, b + 0.05) for a, b in rows[:256]]
    for cls in (ns.extras.Flatbush, ns.extras.RBush):

        def build(cls=cls):
            return cls.load(rows) if cls is ns.extras.Flatbush else cls().load(rows)

        tree = build()
        for a, b, c, d in queries[:10]:
            assert len(tree.search(a, b, c, d)) == np.count_nonzero(
                (x >= a) & (x <= c) & (y >= b) & (y <= d)
            )
        measure(f"{cls.__name__}.build", build, len(rows), number=1)
        measure(
            f"{cls.__name__}.search",
            lambda tree=tree: [tree.search(q) for q in queries],
            len(rows),
            len(queries),
        )
        measure(
            f"{cls.__name__}.nearest.5",
            lambda tree=tree: [tree.neighbors(a, b, 5) for a, b in rows[:256]],
            len(rows),
            256,
        )


if __name__ == "__main__":
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["operation", "size", "library", "median_us"])
    main()
