#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <mapbox/geojson.hpp>
#include <jsoncons_ext/msgpack/msgpack.hpp>
namespace nb=nanobind;
using namespace mapbox::geojson;
NB_MODULE(_core,m){
 nb::class_<Node>(m,"Node")
 .def_static("parse",[](const std::string &s){return Node(Json::parse(s));})
 .def("json",[](const Node &n){return n.value().to_string();})
 .def("pack",[](const Node &n){std::vector<uint8_t> buf;jsoncons::msgpack::encode_msgpack(n.value(),buf);return nb::bytes(buf.data(),buf.size());})
 .def_static("unpack",[](nb::bytes b){
 auto p=reinterpret_cast<const uint8_t*>(b.c_str());
 return Node(jsoncons::msgpack::decode_msgpack<Json>(std::vector<uint8_t>(p,p+b.size())));
 });
}
