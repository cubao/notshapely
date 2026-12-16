# notshapely

对标 Shapely 的 Python 几何库。内部采用定制的 Mapbox GeoJSON，使用 C++17 和 nanobind。第一阶段实现几何容器、有序属性、JSON、MessagePack、Geobuf 及索引。后续将通过 Boost.Geometry 提供与 Shapely 接口对齐的几何计算。

## 开发参考仓库

- ../shapely/ 提供 API 与行为参考。
- ../geobuf-cpp/ 提供 pybind11-geobuf 的 fluent API、编解码和索引。
- ../headers/ 提供上述项目通过 cubao_headers 使用的 Mapbox XYZ、protozero、mio 和 packedrtree。
- ../pybind11-jsoncons/ 提供 Python 值转换参考。
- ../jsoncons/ 提供 jsoncons::ojson 和 MessagePack，保留属性插入顺序。
- ../eigen-core-amalgamate/ 提供合并后的 Eigen 头文件。
