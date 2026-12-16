#include <cassert>
#include <geobuf/index.hpp>
int main()
{
    ns::Point p;
    p.coordinates(ns::Json::parse("[1,2,3]"));
    ns::Feature f;
    f.geometry(p).properties(ns::Json::parse(R"({"a":123})")).id(ns::Json(42));
    auto buf = f.to_geobuf();
    ns::Feature g;
    g.from_geobuf(buf);
    assert(g.id() == 42 && g.properties().at("a") == 123);
    assert(g.as_numpy() == p.as_numpy());
    assert(ns::Feature().from_msgpack(f.to_msgpack()).node.value() ==
           f.node.value());
}
