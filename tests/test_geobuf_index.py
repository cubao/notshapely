"""Packed Geobuf leaf order, file compatibility and exact feature IDs."""

import struct
from pathlib import Path

import numpy as np
import pytest

import notshapely as ns
from notshapely.extras import Flatbush

# Written by the 0.4.1 wheel using to_geobuf(precision=0) and indexing(src, dst).
# Seventeen points force two leaf groups and a partial final group.
FIXTURE = Path(__file__).parent / "fixtures" / "geobuf-0.4.1"
NODE = struct.Struct("<4dQ")


def test_empty_collection():
    data = ns.FeatureCollection([]).to_geobuf()
    tree = ns.GeobufIndex()
    assert tree.init(ns.GeobufIndex.indexing(data), data)
    assert tree.num_features == 0
    assert tree.query([-1, -1], [1, 1]) == set()


def test_pre_hilbert_files_and_memory():
    src, idx = (Path(f"{FIXTURE}.{ext}") for ext in ["pbf", "idx"])
    data, old = src.read_bytes(), idx.read_bytes()
    new = ns.GeobufIndex.indexing_bytes(data)
    rows = [(i * 11 % 17, 16 - i) for i in range(17)]
    assert new != old
    # The tree is the final field. Feature offsets and ID metadata do not move.
    assert new[: -20 * NODE.size] == old[: -20 * NODE.size]
    for mode in ["file", "memory", "repacked"]:
        tree = ns.GeobufIndex()
        if mode == "file":
            assert tree.mmap_init(idx, src)
        else:
            assert tree.init(new if mode == "repacked" else old, data)
        assert tree.query([0, 0], [16, 16]) == set(range(17))
        for i, p in enumerate(rows):
            assert tree.query(p, p) == {i}
            assert tree.decode_feature(i).id() == f"row-{i}"
            assert tree.decode_feature_of_id(f"row-{i}").geometry().bounds == (*p, *p)


@pytest.mark.parametrize("count", [0, 1, 16, 17, 128, 2049])
def test_packed_geobuf_search(count, tmp_path):
    rng = np.random.default_rng(43)
    xy = rng.integers(-100, 101, (count, 2)).astype(float)
    if count > 128:
        # Collapse the cluster into one global Hilbert cell.
        xy[-1] = [1e9, 1e9]
    boxes = np.column_stack((xy, xy + rng.integers(1, 11, xy.shape)))
    empty = ns.from_wkt("LINESTRING EMPTY")
    rows, ids = [], []
    for i, bounds in enumerate(boxes):
        if i % 5 == 0:
            rows.append(ns.Feature(empty, {}))
        ids.append(len(rows))
        rows.append(ns.Feature(ns.box(*bounds), {}).id(f"box-{i}"))
    rows.append(ns.Feature(empty, {}))
    data = ns.FeatureCollection(rows).to_geobuf(precision=0)
    src, dst = tmp_path / "boxes.pbf", tmp_path / "boxes.idx"
    src.write_bytes(data)
    assert ns.GeobufIndex.indexing(src, dst)
    packed = ns.GeobufIndex.indexing_bytes(data)
    assert dst.read_bytes() == packed
    tree = ns.GeobufIndex()
    assert tree.init(packed)
    mapped = ns.GeobufIndex()
    assert mapped.mmap_init(dst, src)
    assert mapped.num_features == len(rows)
    assert tree.query([-1e10, -1e10], [1e10, 1e10]) == set(ids)
    assert mapped.query([1000, 1000], [2000, 2000]) == set()
    if not count:
        return
    flat = Flatbush.load(boxes)
    # Geobuf stores top-down nodes, each with the *original* feature number.
    leaves = list(NODE.iter_unpack(packed[-count * NODE.size :]))
    order = flat.search(flat.bounds)
    assert [node[4] for node in leaves] == [ids[i] for i in order]
    np.testing.assert_array_equal([node[:4] for node in leaves], boxes[order])
    starts = rng.integers(-120, 121, (24, 2))
    windows = np.vstack([boxes[:4], np.column_stack((starts, starts + 50)), boxes[-1]])
    for window in windows:
        lo, hi = window[:2], window[2:]
        keep = ((boxes[:, :2] <= hi) & (boxes[:, 2:] >= lo)).all(axis=1)
        expected = set(np.array(ids)[keep].tolist())
        assert {ids[i] for i in flat.search(window)} == expected
        for index in (tree, mapped):
            result = index.query(lo, hi)
            assert type(result) is set and result == expected
    for i in (0, count - 1):
        assert mapped.decode_feature(ids[i]).id() == f"box-{i}"
        assert mapped.decode_feature_of_id(f"box-{i}").geometry().bounds == tuple(
            boxes[i]
        )


def test_packed_tree_validates_offsets_and_rebuilds_bounds():
    original = Path(f"{FIXTURE}.idx").read_bytes()
    start = len(original) - 20 * NODE.size
    tree = ns.GeobufIndex()
    assert tree.init(original)
    for node, offset in [(0, 2), (1, 4), (2, 20), (3, 17)]:
        bad = bytearray(original)
        struct.pack_into("<Q", bad, start + node * NODE.size + 32, offset)
        with pytest.raises(ValueError, match="Invalid tree offset"):
            tree.init(bytes(bad))
        assert tree.query([0, 16], [0, 16]) == {0}
    # Untrusted parent envelopes must not let a point query accept a subtree.
    stale = bytearray(original)
    for node in range(3):
        struct.pack_into("<4d", stale, start + node * NODE.size, 0, 16, 0, 16)
    assert tree.init(bytes(stale))
    assert tree.query([0, 16], [0, 16]) == {0}
    assert tree.query([6, 0], [6, 0]) == {16}


def test_full_query_with_missing_or_repeated_feature_numbers():
    # A leaf count equal to the feature count need not cover every feature.
    data = Path(f"{FIXTURE}.idx").read_bytes()
    tree = ns.GeobufIndex()
    for last in [(6, 0, 6, 0, 15), (np.inf, np.inf, -np.inf, -np.inf, 16)]:
        assert tree.init(data[: -NODE.size] + NODE.pack(*last))
        assert tree.query([-1, -1], [17, 17]) == set(range(16))
    # Reinitialization must discard all state specific to the previous tree.
    assert tree.init(data)
    assert tree.query([0, 0], [16, 16]) == set(range(17))
    assert tree.init(data[: -NODE.size] + NODE.pack(6, 0, 6, 0, 15))
    assert tree.query([0, 0], [16, 16]) == set(range(16))


def test_legacy_segment_tree(tmp_path):
    legacy = pytest.importorskip("pybind11_geobuf")
    src, dst = tmp_path / "lines.pbf", tmp_path / "lines.idx"
    line = ns.LineString([(i, i % 2) for i in range(40)])
    src.write_bytes(
        ns.FeatureCollection([ns.Feature(line, {}).id("route")]).to_geobuf()
    )
    assert legacy.GeobufIndex.indexing(
        str(src), str(dst), packed_rtree="per_line_segment"
    )
    tree = ns.GeobufIndex()
    assert tree.mmap_init(dst, src)
    assert tree.query([-1, -1], [40, 2]) == {0}
    assert tree.query([19, 1], [19, 1]) == {0}
    assert tree.query([21, 2], [21, 2]) == set()
    assert tree.decode_feature_of_id("route").id() == "route"


@pytest.mark.parametrize("initial", ["memory", "mapped"])
def test_failed_replacement_keeps_query_and_decode_state(tmp_path, initial):
    data = ns.FeatureCollection(
        [ns.Feature(ns.Point(1.25, 2, 3), {"label": "original"}).id("old")]
    ).to_geobuf()
    packed = ns.GeobufIndex.indexing(data)
    tree = ns.GeobufIndex()
    src, idx = tmp_path / "数据.pbf", tmp_path / "数据.idx"
    src.write_bytes(data)
    assert tree.indexing(src, idx)
    if initial == "memory":
        assert tree.init(packed, data)
    else:
        assert tree.mmap_init(idx, src)

    replacement = ns.FeatureCollection(
        [ns.Feature(), ns.Feature(ns.Point(6, 7)).id(123)]
    ).to_geobuf()
    other, truncated = tmp_path / "other.idx", tmp_path / "truncated.pbf"
    other.write_bytes(ns.GeobufIndex.indexing(replacement))
    truncated.write_bytes(replacement[:-1])
    for load in (
        lambda: tree.mmap_init(other, truncated),
        lambda: tree.mmap_init(truncated),
        lambda: tree.init(other.read_bytes(), replacement[:-1]),
    ):
        with pytest.raises(ValueError, match="size mismatch"):
            load()
        assert tree.num_features == 1 and tree.ids == {"old": 0}
        assert tree.query([1, 1], [2, 2]) == {0}
        assert tree.decode_feature_of_id("old").properties("label") == "original"
        assert tree.decode_feature(0).geometry().z == 3
    assert tree.init(other.read_bytes())
    with pytest.raises(IndexError):
        tree.decode_feature(0)
    assert tree.ids == {"123": 1}
    assert tree.init(packed)
    assert tree.mmap_init(src)
    assert tree.decode_feature(0).id() == "old"


def test_index_requires_matching_collection_header_and_feature_spans():
    payload = ns.FeatureCollection(
        [ns.Feature(ns.Point(2, 3)), ns.Feature(ns.Point(4, 5))]
    ).to_geobuf()
    packed = ns.GeobufIndex.indexing(payload)
    tree = ns.GeobufIndex()
    assert tree.init(packed, payload)
    # The first two bytes encode the precision. A Feature tag takes the same
    # space as the FeatureCollection tag but does not describe this index.
    head = tree.header_size
    assert payload[head] == 0x22
    wrong_type = payload[:head] + b"\x2a" + payload[head + 1 :]
    with pytest.raises(ValueError):
        tree.init(packed, wrong_type)
    assert tree.decode_feature(1).geometry().x == 4
    # Offsets are small single-byte varints in this two-feature fixture.
    first, middle, last, end = tree.offsets
    spans = bytes([first, middle, last, end])
    assert packed.count(spans) == 1
    with pytest.raises(ValueError):
        tree.init(packed.replace(spans, bytes([first, first, last, end])))
    assert tree.init(
        packed.replace(spans, bytes([first, middle + 1, last, end])), payload
    )
    with pytest.raises(ValueError, match="feature"):
        tree.decode_feature(0)


def test_collection_metadata_and_feature_id_fallbacks(tmp_path):
    rows = [
        ns.Feature(),
        ns.Feature(ns.Point(2, 3), {"id": "A", "feature_id": 1}),
        ns.Feature(ns.Point(4, 5), {"feature_id": "B", "fid": 2}),
        ns.Feature(ns.Point(6, 7), {"fid": "C"}),
        ns.Feature(ns.Point(8, 9), {"id": "D"}).id("A"),
    ]
    data = ns.FeatureCollection(rows).custom_properties("title", "sites").to_geobuf()
    tree = ns.GeobufIndex()
    assert tree.init(tree.indexing(data), data)
    assert tree.ids == {"A": 1, "B": 2, "C": 3}
    assert tree.offsets[-2] < tree.offsets[-1] == len(data)
    assert tree.query([0, 0], [10, 10]) == {1, 2, 3, 4}
    order = [4, 0, 1, 3, 2, 2]
    assert [f.to_dict() for f in tree.decode_features(order)] == [
        rows[i].to_dict() for i in order
    ]
    assert tree.decode_feature_of_id("A").geometry().x == 2
    src = tmp_path / "data.pbf"
    src.write_bytes(data)
    with pytest.raises(ValueError, match="paths"):
        tree.indexing(src, src)
    assert src.read_bytes() == data


def test_reject_features_after_collection_metadata():
    # Two empty Features separated by an unknown collection field.
    data = bytes.fromhex("22 06 0a 00 28 01 0a 00")
    assert len(ns.FeatureCollection().from_geobuf(data)) == 2
    with pytest.raises(ValueError, match="Non-contiguous"):
        ns.GeobufIndex.indexing(data)
