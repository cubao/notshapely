"""Run with a library name and optionally --snapshot. RSS units follow getrusage."""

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
stages = [base, mid, peak()]
if "--snapshot" in sys.argv[2:]:
    if sys.argv[1] == "gometry":
        items = list(idx.values())
    elif sys.argv[1] == "shapely":
        items = idx.geometries.copy()
    else:
        items = idx.geometries
    assert len(items) == len(points)
    stages.append(peak())
print(sys.argv[1], *stages)
