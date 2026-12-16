#include <geobuf/geobuf.hpp>
#include <jsoncons_ext/msgpack/msgpack.hpp>
#include <mapbox/geojson.hpp>
#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
namespace nb = nanobind;
using namespace mapbox::geojson;
NB_MODULE(_core, m)
{
    nb::class_<Node>(m, "Node")
        .def("encode",
             [](const Node &n, bool xyz) {
                 auto s = Codec().encode(n.value(), xyz ? 3 : 2);
                 return nb::bytes(s.data(), s.size());
             })
        .def_static("decode",
                    [](nb::bytes b) {
                        return Node(Codec().decode(b.c_str(), b.size()));
                    })
        .def_static("parse",
                    [](const std::string &s) { return Node(Json::parse(s)); })
        .def("json", [](const Node &n) { return n.value().to_string(); })
        .def("pack",
             [](const Node &n) {
                 std::vector<uint8_t> buf;
                 jsoncons::msgpack::encode_msgpack(n.value(), buf);
                 return nb::bytes(buf.data(), buf.size());
             })
        .def_static("unpack", [](nb::bytes b) {
            auto p = reinterpret_cast<const uint8_t *>(b.c_str());
            return Node(jsoncons::msgpack::decode_msgpack<Json>(
                std::vector<uint8_t>(p, p + b.size())));
        });
}
