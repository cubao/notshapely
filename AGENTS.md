# notshapely

对标 Shapely 的 Python 几何库。内部采用定制的 Mapbox GeoJSON，使用 C++17 和 nanobind。第一阶段实现几何容器、有序属性、JSON、MessagePack、Geobuf 及索引。通过 Boost.Geometry 提供与 Shapely 接口对齐的几何计算。

## 开发参考仓库

- ../shapely/ 提供 API 与行为参考。
- ../boost/ 提供 Boost.Geometry 头文件，导入后保持原样。
- ../geobuf-cpp/ 提供 pybind11-geobuf 的 fluent API、编解码和索引。
- ../headers/ 提供上述项目通过 cubao_headers 使用的 Mapbox XYZ、mio 和 packedrtree。
- ../protozero/ 提供官方 Geobuf 编解码依赖，版本见 docs/dependencies.md。
- ../fast-crossing/ 和 ../headers/ 提供点在多边形内判断的实现参考。
- ../flatbush/ 和 ../rbush/ 提供空间索引接口参考，C++ 实现复用 packedrtree.hpp。
- ../pybind11-jsoncons/ 提供 Python 值转换参考。
- ../jsoncons/ 提供 jsoncons::ojson 和 MessagePack，保留属性插入顺序。
- ../eigen-core-amalgamate/ 提供合并后的 Eigen 头文件。

## 开发约定

相关 C++ 源码维护在 src/notshapely/include/。导入时保留许可证，记录来源、版本和路径，先逐字节复制并独立提交，再修改和格式化。构建不能依赖相邻仓库。
用标准库替换 Mapbox variant 等兼容层。避免 RapidJSON 和 pybind11。属性用 attr() 读取，attr(value) 返回 self。仅暴露只读 float64 N×3 as_numpy() 快照。
提交前用 make test 验证，分发前用 make package 验证。

## C++ 与 Python 边界

业务能力在 C++17 头文件中实现，必须能在无 Python 环境下使用。nanobind 仅负责导出接口、类型转换和生命周期管理，Python 包只重导出符号。Geobuf 解码直接填充 Mapbox 容器，禁止通过 JSON 文本中转。新增测试和 benchmark 仅从 Python 侧调用。

## 几何运算

以 Mapbox 为存储，Boost.Geometry 仅作内部 XY 运算表示。保持几何值与缓存一致，setter 替换几何节点，禁止绕过 setter 原地改动已缓存坐标。全局函数和对象接口共用 C++ 实现，接受 Geometry 和 Feature，几何结果返回 Mapbox。新增测试和基准在 Python 侧对照 Shapely。运行 make lint_install 安装 hook，make lint 全量检查。禁止格式化或直接修改 include/boost 下的源码。

Shapely 的原始测试保存在 reference/shapely/，不要格式化。差分用例放在 tests/，两边用相同 WKT 独立初始化。修改绑定后检查构建生成的主模块与 extras 类型存根。Geobuf 跨库测试使用 pybind11-geobuf，生产包不依赖它。
