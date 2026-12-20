#pragma once
#include "geobuf.hpp"
#include <functional>
#include <packedrtree.hpp>
namespace mapbox::geojson
{
inline std::string build_index(const char *head, size_t len)
{
    using namespace FlatGeobuf;
    Codec codec;
    auto fc = codec.decode(head, len);
    R r(head, len);
    if (!r.next(4))
        throw std::invalid_argument("Expected FeatureCollection");
    auto data = r.get_message();
    std::string out;
    W w(out);
    w.add_uint32(1, data.data().data() - head - 1 -
                        protozero::length_of_varint(data.data().size()));
    std::vector<uint64_t> offsets;
    while (true) {
        offsets.push_back(data.data().data() - head);
        if (!data.next() || data.tag() != 1)
            break;
        data.skip();
    }
    offsets.push_back(len);
    auto &features = std::get<Node::Children>(fc.data);
    if (offsets.size() != features.size() + 2)
        throw std::invalid_argument("Non-contiguous features");
    w.add_uint32(2, features.size());
    w.add_packed_uint64(3, offsets.begin(), offsets.end());
    std::vector<uint32_t> ids;
    std::vector<NodeItem> items;
    items.reserve(features.size());
    for (size_t i = 0; i < features.size(); ++i) {
        auto &f = features[i].fields;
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
        auto visit = [&](auto &&self, const auto &v) -> void {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, Point>)
                box.expand(NodeItem{v.x, v.y, v.x, v.y, 0});
            else if constexpr (std::is_same_v<T, Node>)
                std::visit([&](auto &a) { self(self, a); }, v.data);
            else if constexpr (!std::is_same_v<T, std::monostate>)
                for (auto &child : v)
                    self(self, child);
        };
        visit(visit, features[i]);
        if (box.minX <= box.maxX)
            items.push_back(box);
    }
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
        auto data = load_bytes(src);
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
                tmp.load_tree(r.get_message());
                break;
            default:
                r.skip();
            }
        if (keys.size() != idx.size() ||
            tmp.offsets.size() != size_t(tmp.num_features) + 2 ||
            !std::is_sorted(tmp.offsets.begin(), tmp.offsets.end()) ||
            tmp.header_size > tmp.offsets.front())
            throw std::invalid_argument("Invalid index");
        for (size_t i = 0; i < keys.size(); i++) {
            if (idx[i] >= tmp.num_features)
                throw std::invalid_argument("Invalid ID");
            tmp.ids.emplace(keys[i], idx[i]);
        }
        *this = std::move(tmp);
        return true;
    }
    template <class Data> void parse_header(const Data &data)
    {
        if (offsets.empty() || offsets.back() != data.size())
            throw std::invalid_argument("Index/file size mismatch");
        R r(data.data(), header_size);
        Codec c;
        while (r.next())
            switch (r.tag()) {
            case 1:
                c.keys.push_back(r.get_string());
                break;
            case 2:
                c.dim = r.get_uint32();
                if (c.dim != 2 && c.dim != 3)
                    throw std::invalid_argument("Invalid dimensions");
                break;
            case 3: {
                auto e = r.get_uint32();
                if (e > 18)
                    throw std::invalid_argument("Invalid precision");
                c.scale = std::pow(10, e);
                break;
            }
            default:
                r.skip();
            }
        decoder.keys = std::move(c.keys);
        decoder.scale = c.scale;
        decoder.dim = c.dim;
    }
    bool mmap_init(const fs::path &path)
    {
        mio::mmap_source data(path.string());
        parse_header(data);
        storage.clear();
        file = std::move(data);
        return true;
    }
    bool mmap_init(const fs::path &idx, const fs::path &path)
    {
        init(load_bytes(idx));
        return mmap_init(path);
    }
    Feature decode_feature(size_t i)
    {
        if ((!file.is_open() && storage.empty()) || i >= num_features)
            throw std::out_of_range("Feature unavailable");
        R r((file.is_open() ? file.data() : storage.data()) + offsets[i],
            offsets[i + 1] - offsets[i]);
        if (!r.next() || r.tag() != 1)
            throw std::invalid_argument("Invalid feature");
        return Feature(decoder.read(r.get_message(), 5));
    }
    Feature decode_feature_of_id(const std::string &id)
    {
        return decode_feature(ids.at(id));
    }
    std::vector<Feature> decode_features(const std::vector<size_t> &indices)
    {
        std::vector<Feature> out;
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
