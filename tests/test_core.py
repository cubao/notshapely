import numpy as np
import pytest

import notshapely as n

ring = [[0, 0], [0, 1], [1, 0], [0, 0]]


@pytest.mark.parametrize(
    "g",
    [
        n.Point(1, 2, 3),
        n.MultiPoint(ring),
        n.LineString(ring),
        n.MultiLineString([ring, ring]),
        n.Polygon([ring]),
        n.MultiPolygon([[ring], [ring]]),
        n.GeometryCollection([n.Point(1, 2), n.Polygon([ring])]),
        n.FeatureCollection(),
        n.Feature(),
    ],
)
def test_roundtrip(g, tmp_path):
    for ext in ["json", "mpk", "pbf"]:
        path = tmp_path / f"data.{ext}"
        assert g.dump(path) is g
        assert n.GeoJSON().load(path).to_dict() == g.to_dict()


def test_native():
    f = n.Feature()
    props = {"z": None, "b": True, "a": [1, {"文本": False}], "i": 2**60, "j": -7}
    assert f.geometry(n.Point(1, 2, 3)).properties(props).id(5) is f
    for fmt in ["msgpack", "geobuf", "json"]:
        b = getattr(f, "to_" + fmt)()
        out = n.Feature()
        assert getattr(out, "from_" + fmt)(b) is out
        assert out.to_dict() == f.to_dict()
        assert list(out.properties()) == list(props)
    assert n.Feature.__module__ == "notshapely._core"


def test_numpy():
    p = n.LineString([[1, 2], [3, 4]])
    a = p.as_numpy()
    p.coordinates([])
    del p
    np.testing.assert_array_equal(a, [[1, 2, 0], [3, 4, 0]])
    assert a.dtype == np.float64 and not a.flags.writeable
    assert n.Point().as_numpy().shape == (0, 3)
    with pytest.raises(ValueError):
        a[0, 0] = 9
    assert not hasattr(n.Point, "to_numpy")


def test_indexed_lines_numpy():
    # Also runs on wasm32, where NumPy indices use four bytes.
    xy = np.empty((2, 1025, 2))
    xy[:, :, 0] = np.arange(1025)
    xy[:, :, 1] = [[0], [10]]
    lines = n.linestrings(xy)
    tree = n.STRtree(lines)
    window = n.box(31.5, -1, 48.25, 1)
    probe = n.Point(32, 2)
    for _ in range(3):
        ids = tree.query(window, predicate="intersects")
        assert ids.dtype == np.intp
        np.testing.assert_array_equal(ids, [0])
        np.testing.assert_array_equal(tree.query(probe, "dwithin", 2), [0])
        assert lines[0].project(probe) == 32
        assert lines[0].intersection(window).length == 16.75
    xy[1, 100, 0] = np.nan
    with pytest.raises(ValueError, match="Non-finite"):
        n.linestrings(xy)


@pytest.mark.parametrize("legacy", [False, True])
def test_index(tmp_path, legacy):
    old = pytest.importorskip("pybind11_geobuf") if legacy else n
    fc = n.FeatureCollection(
        [n.Feature(n.Point(i, i), {"x": i}).id(i + 1) for i in range(30)]
    )
    src, idx = map(str, [tmp_path / "data.pbf", tmp_path / "data.idx"])
    for writer, reader in [(n, old), (old, n)]:
        data = writer.Encoder().encode(fc if writer is n else fc.to_dict())
        with open(src, "wb") as f:
            f.write(data)
        assert writer.GeobufIndex.indexing(src, idx)
        index = reader.GeobufIndex()
        assert index.mmap_init(idx, src)
        assert index.query([1.5, 1.5], [3.5, 3.5]) == {2, 3}
        assert index.decode_feature_of_id("4") is not None
        if reader is n:
            assert index.decode_feature(3).id() == 4
            assert index.decode_feature_of_id("4").properties() == {"x": 3}
            assert n.Decoder().decode(data)[3].id() == 4
        # Windows cannot truncate files while the previous reader maps them.
        del index


def test_empty_feature_in_collection():
    f = n.FeatureCollection([n.Feature(), n.Feature(n.Point(1, 2))])
    assert n.FeatureCollection().from_geobuf(f.to_geobuf()).to_dict() == f.to_dict()
