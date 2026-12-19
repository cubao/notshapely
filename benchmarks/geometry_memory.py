"""Run with a library name in a fresh process. RSS units follow getrusage."""

import importlib
import resource
import sys
import numpy as np

lib = importlib.import_module(sys.argv[1])
xy = np.random.default_rng(42).random((100000, 2))


def peak():
    return resource.getrusage(resource.RUSAGE_SELF).ru_maxrss


base = peak()
points = lib.points(xy)
mid = peak()
idx = (lib.SpatialIndex if sys.argv[1] == "gometry" else lib.STRtree)(points)
print(sys.argv[1], base, mid, peak())
