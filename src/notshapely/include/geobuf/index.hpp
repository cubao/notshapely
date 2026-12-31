#pragma once
#include "geobuf.hpp"
#include <packedrtree.hpp>
namespace mapbox::geojson
{
inline std::string build_index(const char *head, size_t len)
{
    using namespace FlatGeobuf;
    Codec codec;
    R r(head, len);
    auto header_size = codec.read_header(r);
    if (r.tag() != 4)
        throw std::invalid_argument("Expected FeatureCollection");
    auto data = r.get_message();
    // The index stores offsets before IDs. Scan the contiguous feature
    // frames first, then decode just one feature at a time for IDs and boxes.
    std::vector<uint64_t> offsets;
    auto scan = data;
    while (true) {
        offsets.push_back(scan.data().data() - head);
        if (!scan.next() || scan.tag() != 1)
            break;
        if (scan.wire_type() != protozero::pbf_wire_type::length_delimited)
            throw std::invalid_argument("Invalid feature");
        scan.skip();
    }
    auto count = offsets.size() - 1;
    if (count > UINT32_MAX || header_size > UINT32_MAX)
        throw std::overflow_error("Geobuf index too large");
    offsets.push_back(len);
    std::string out;
    W w(out);
    w.add_uint32(1, uint32_t(header_size));
    w.add_uint32(2, uint32_t(count));
    w.add_packed_uint64(3, offsets.begin(), offsets.end());
    std::vector<uint32_t> ids;
    std::vector<NodeItem> items;
    items.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        data.next();
        auto feature = codec.read(data.get_message(), 5, 1);
        auto &f = feature.fields;
        auto &props = f.at("properties");
        const Json *id = nullptr;
        if (f.contains("id"))
            id = &f.at("id");
        else
            for (auto key : {"id", "feature_id", "fid"})
                if (props.contains(key)) {
                    id = &props.at(key);
                    break;
                }
        if (id && !id->is_null()) {
            w.add_string(4, id->as<std::string>());
            ids.push_back(i);
        }
        auto box = NodeItem::create(i);
        visit_points(feature, [&](const Point &v) {
            box.expand(NodeItem{v.x, v.y, v.x, v.y, 0});
        });
        if (box.minX <= box.maxX)
            items.push_back(box);
    }
    // Collection properties may follow the features. The offset table
    // cannot describe features interleaved with collection metadata.
    if (data && !std::get<Node::Children>(codec.read(data, 4).data).empty())
        throw std::invalid_argument("Non-contiguous features");
    if (!ids.empty())
        w.add_packed_uint32(5, ids.begin(), ids.end());
    if (!items.empty()) {
        // Sort the index only. NodeItem::offset still addresses the original
        // feature, including gaps where empty geometries have no leaf.
        PackedRTree tree(std::move(items));
        auto e = tree.getExtent();
        W sub(w, 8);
        sub.add_double(1, e.minX);
        sub.add_double(2, e.minY);
        sub.add_double(3, e.maxX);
        sub.add_double(4, e.maxY);
        sub.add_uint32(5, tree.getNumItems());
        sub.add_uint32(6, tree.getNumNodes());
        sub.add_uint32(7, tree.getNodeSize());
        tree.streamWrite([&](const uint8_t *p, size_t n) {
            sub.add_bytes(8, (const char *)p, n);
        });
    }
    return out;
}
} // namespace mapbox::geojson
#include <api.hpp>
#include <mio/mio.hpp>
#include <set>
#include <string_view>
namespace ns
{
struct GeobufIndex
{
    uint32_t header_size = 0, num_features = 0;
    std::vector<uint64_t> offsets;
    std::map<std::string, uint32_t> ids;
    mio::mmap_source file;
    std::string storage;
    static std::string indexing_bytes(const char *source, size_t length)
    {
        return build_index(source, length);
    }
    bool init(std::string_view index, std::string source)
    {
        GeobufIndex tmp;
        tmp.init(index);
        tmp.parse_header(source);
        tmp.storage = std::move(source);
        *this = std::move(tmp);
        return true;
    }
    std::unique_ptr<FlatGeobuf::PackedRTree> tree;
    bool all_features_indexed = false;
    Codec decoder;
    static bool indexing(const fs::path &src, const fs::path &dst)
    {
        std::error_code ec;
        if (fs::equivalent(src, dst, ec))
            throw std::invalid_argument("Index and data paths must differ");
        mio::mmap_source data(src.native());
        dump_bytes(dst, build_index(data.data(), data.size()));
        return true;
    }
    void load_tree(R r)
    {
        size_t count = 0, size = 0;
        protozero::data_view bytes;
        while (r.next())
            switch (r.tag()) {
            case 5:
                count = r.get_uint32();
                break;
            case 7:
                size = r.get_uint32();
                break;
            case 8:
                bytes = r.get_view();
                break;
            default:
                r.skip();
            }
        using namespace FlatGeobuf;
        if (!count)
            return;
        if (size < 2 || size > 65535)
            throw std::invalid_argument("Invalid tree");
        if (bytes.size() != PackedRTree::size(count, size))
            throw std::invalid_argument("Invalid tree size");
        tree =
            std::make_unique<PackedRTree>(bytes.data(), count, uint16_t(size));
        // Legacy segment indexes can repeat a feature ID. Only a complete
        // permutation of nonempty features allows direct enumeration.
        all_features_indexed = count == num_features;
        std::vector<bool> seen(all_features_indexed ? count : 0);
        tree->leaves([&](const NodeItem &item) {
            if (item.offset >= num_features)
                throw std::invalid_argument("Invalid tree offset");
            if (all_features_indexed) {
                all_features_indexed = !seen[item.offset] &&
                                       item.minX <= item.maxX &&
                                       item.minY <= item.maxY;
                seen[item.offset] = true;
            }
        });
    }
    bool init(std::string_view bytes)
    {
        GeobufIndex tmp;
        R r(bytes.data(), bytes.size());
        std::vector<std::string> keys;
        std::vector<uint32_t> idx;
        std::optional<R> packed;
        while (r.next())
            switch (r.tag()) {
            case 1:
                tmp.header_size = r.get_uint32();
                break;
            case 2:
                tmp.num_features = r.get_uint32();
                break;
            case 3:
                for (auto v : r.get_packed_uint64())
                    tmp.offsets.push_back(v);
                break;
            case 4:
                keys.push_back(r.get_string());
                break;
            case 5:
                for (auto v : r.get_packed_uint32())
                    idx.push_back(v);
                break;
            case 8:
                packed = r.get_message();
                break;
            default:
                r.skip();
            }
        // Each feature has a nonempty frame. The final offset records the
        // source length and can equal the end of the last feature.
        if (keys.size() != idx.size() || tmp.offsets.size() < 2 ||
            tmp.offsets.size() - 2 != tmp.num_features ||
            tmp.header_size > tmp.offsets.front() ||
            tmp.offsets[tmp.num_features] > tmp.offsets.back())
            throw std::invalid_argument("Invalid index");
        for (size_t i = 0; i < tmp.num_features; ++i)
            if (tmp.offsets[i] >= tmp.offsets[i + 1])
                throw std::invalid_argument("Invalid feature offsets");
        if (packed)
            tmp.load_tree(*packed);
        for (size_t i = 0; i < keys.size(); i++) {
            if (idx[i] >= tmp.num_features)
                throw std::invalid_argument("Invalid ID");
            tmp.ids.emplace(std::move(keys[i]), idx[i]);
        }
        *this = std::move(tmp);
        return true;
    }
    template <class Data> void parse_header(const Data &data)
    {
        if (offsets.empty() || offsets.back() != data.size())
            throw std::invalid_argument("Index/file size mismatch");
        R r(data.data(), data.size());
        Codec c;
        if (c.read_header(r) != header_size || r.tag() != 4)
            throw std::invalid_argument("Index/header mismatch");
        auto payload = r.get_message().data();
        if (size_t(payload.data() - data.data()) != offsets.front() ||
            offsets[num_features] - offsets.front() > payload.size())
            throw std::invalid_argument("Index/collection mismatch");
        decoder = std::move(c);
    }
    bool mmap_init(const fs::path &path)
    {
        mio::mmap_source data(path.native());
        parse_header(data);
        std::string().swap(storage);
        file = std::move(data);
        return true;
    }
    bool mmap_init(const fs::path &idx, const fs::path &path)
    {
        // Commit the pair only after both mappings pass validation.
        GeobufIndex tmp;
        mio::mmap_source index(idx.native());
        tmp.init({index.data(), index.size()});
        tmp.mmap_init(path);
        *this = std::move(tmp);
        return true;
    }
    Feature decode_feature(size_t i)
    {
        if ((!file.is_open() && storage.empty()) || i >= num_features)
            throw std::out_of_range("Feature unavailable");
        R r((file.is_open() ? file.data() : storage.data()) + offsets[i],
            offsets[i + 1] - offsets[i]);
        if (!r.next() || r.tag() != 1 ||
            r.wire_type() != protozero::pbf_wire_type::length_delimited)
            throw std::invalid_argument("Invalid feature");
        auto feature = r.get_message();
        if (r)
            throw std::invalid_argument("Invalid feature span");
        return Feature(decoder.read(feature, 5, 1));
    }
    Feature decode_feature_of_id(const std::string &id)
    {
        return decode_feature(ids.at(id));
    }
    std::vector<Feature> decode_features(const std::vector<size_t> &indices)
    {
        std::vector<Feature> out;
        out.reserve(indices.size());
        for (auto i : indices)
            out.push_back(decode_feature(i));
        return out;
    }
    template <class Emit>
    void visit(std::array<double, 2> lo, std::array<double, 2> hi,
               Emit emit) const
    {
        if (!tree)
            return;
        FlatGeobuf::NodeItem q{lo[0], lo[1], hi[0], hi[1], 0};
        if (all_features_indexed && q.covers(tree->getExtent())) {
            for (uint32_t i = 0; i < num_features; ++i)
                emit(i);
            return;
        }
        tree->visit(q, [&](const auto &b) {
            // Some legacy writers keep inverted bounds for empty features.
            if (b.minX <= b.maxX && b.minY <= b.maxY)
                emit(uint32_t(b.offset));
            return false;
        });
    }
    std::set<uint32_t> query(std::array<double, 2> lo,
                             std::array<double, 2> hi) const
    {
        std::set<uint32_t> hits;
        visit(lo, hi, [&](uint32_t id) { hits.insert(hits.end(), id); });
        return hits;
    }
};
} // namespace ns
