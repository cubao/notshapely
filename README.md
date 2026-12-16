# notshapely

对标 Shapely 的 Python 几何库。内部采用定制的 Mapbox GeoJSON，使用 C++17 和 nanobind。第一阶段实现几何容器、有序属性、JSON、MessagePack、Geobuf 及索引。后续将通过 Boost.Geometry 提供与 Shapely 接口对齐的几何计算。

## 开发参考仓库

- ../shapely/ 提供 API 与行为参考。
- ../geobuf-cpp/ 提供 pybind11-geobuf 的 fluent API、编解码和索引。
- ../headers/ 提供上述项目通过 cubao_headers 使用的 Mapbox XYZ、protozero、mio 和 packedrtree。
- ../pybind11-jsoncons/ 提供 Python 值转换参考。
- ../jsoncons/ 提供 jsoncons::ojson 和 MessagePack，保留属性插入顺序。
- ../eigen-core-amalgamate/ 提供合并后的 Eigen 头文件。

## 开发与验证

准备 uv、CMake、C++17 编译器。用 `make build` 在 .venv 中安装可编辑包，`make test` 运行独立 C++ 和 Python 测试。安装 pybind11-geobuf 后会额外运行跨库测试。用 `make package` 生成 sdist 和 wheel，`make install` 安装 wheel。用 `make format` 和 `make lint` 格式化和检查代码。

## 使用

```python
import notshapely as ns

f = ns.Feature().geometry(ns.Point(1, 2, 3)).properties({"name": "上海"}).id(7)
data = f.to_geobuf()
copy = ns.Feature().from_geobuf(data)
coords = copy.as_numpy()
ns.FeatureCollection([f]).dump("points.pbf")
ns.GeobufIndex.indexing("points.pbf", "points.idx")
index = ns.GeobufIndex()
index.mmap_init("points.idx", "points.pbf")
assert index.decode_feature_of_id("7").properties()["name"] == "上海"
assert index.query([0, 0], [2, 3]) == {0}
```

属性无参读取，传值修改并返回自身。读取的几何和属性是副本。as_numpy() 返回只读 float64 N×3 快照，二维坐标补零，复合几何按顺序展开。

to_json()/from_json() 使用字符串，to_msgpack()/from_msgpack() 和 to_geobuf()/from_geobuf() 使用 bytes。文件 load()/dump() 支持 .json、.geojson、.mpk、.msgpack、.pbf 和 .geobuf。Geobuf 使用六位小数精度和统一坐标维度，数字 ID 沿用 pybind11-geobuf 的 int64 编码。LinearRing 作为多边形环使用，Geobuf 没有独立环类型。空间查询返回包围盒相交的要素序号。

C++ 使用 src/notshapely/include 作为包含目录，入口为 api.hpp 和 geobuf/index.hpp。独立示例见 tests/native.cpp。依赖版本见 [依赖清单](docs/dependencies.md)。Boost.Geometry 计算仍在规划中。
