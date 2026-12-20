"""Report peak RSS in native getrusage units or in MiB with --csv."""

import csv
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
if "--csv" in sys.argv:
    # getrusage reports bytes on macOS and KiB on Linux.
    divisor = 1024**2 if sys.platform == "darwin" else 1024
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["operation", "size", "library", "peak_mib"])
    for stage, value in zip(("Input", "Points", "Tree", "Snapshot"), stages):
        writer.writerow([stage, len(xy), sys.argv[1], value / divisor])
else:
    print(sys.argv[1], *stages)
