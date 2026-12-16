"""Time point-in-polygon and spatial queries with fixed random inputs."""

from statistics import median
from timeit import repeat

import numpy as np
import shapely as sh

import notshapely as ns


def measure(name, fn, units=1, number=10):
    elapsed = median(repeat(fn, number=number, repeat=7))
    print(f"{name:38s} {elapsed * 1e6 / (units * number):9.3f} us/op")


def main():
    rng = np.random.default_rng(42)
    theta = np.linspace(0, 2 * np.pi, 4096, endpoint=False)
    ring = np.column_stack((np.cos(theta), np.sin(theta))).tolist()
    poly = ns.Polygon(ring)
    oracle = sh.Polygon(ring)
    points = rng.uniform(-1.2, 1.2, (10000, 2))
    x, y = points.T
    np.testing.assert_equal(ns.contains_xy(poly, x, y), sh.contains_xy(oracle, x, y))

    def cold():
        ns.destroy_prepared(poly)
        ns.contains_xy(poly, 0.0, 0.0)

    measure("4096 edges, reset + first contains_xy", cold)
    measure("random XY batch, per point", lambda: ns.contains_xy(poly, x, y), len(x))
    measure(
        "Shapely random XY batch, per point",
        lambda: sh.contains_xy(oracle, x, y),
        len(x),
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
        measure(f"{cls.__name__} build 10000 points", build, number=1)
        measure(
            f"{cls.__name__} search",
            lambda tree=tree: [tree.search(q) for q in queries],
            len(queries),
        )
        measure(
            f"{cls.__name__} nearest 5",
            lambda tree=tree: [tree.neighbors(a, b, 5) for a, b in rows[:256]],
            256,
        )


if __name__ == "__main__":
    main()
