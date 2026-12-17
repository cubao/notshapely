# notshapely

notshapely 提供 Shapely 风格的平面几何运算、NumPy 批量查询、GeoJSON 有序属性、JSON 与 MessagePack 读写、Geobuf 编解码及文件和内存索引。空间索引包括顶层的 `STRtree` 和 `notshapely.extras` 下的 `Flatbush`、`RBush`。接口差异见 [Shapely 兼容性](docs/compatibility.md)。

## 开发参考仓库

- ../shapely/ 提供 API 与行为参考。
- ../boost/ 提供 Boost.Geometry 及其依赖头文件。用 `scripts/vendor_boost.py` 从同一版本导入并核对，构建时只使用仓库内的 Boost。
- ../geobuf-cpp/ 提供 pybind11-geobuf 的 fluent API、编解码和索引。
- ../headers/ 提供上述项目通过 cubao_headers 使用的 Mapbox XYZ、mio 和 packedrtree。
- ../protozero/ 提供官方 Geobuf 编解码依赖，版本见 docs/dependencies.md。
- ../fast-crossing/ 和 ../headers/ 提供点在多边形内判断的实现参考。
- ../flatbush/ 和 ../rbush/ 提供空间索引接口参考，C++ 实现复用 packedrtree.hpp。
- ../pybind11-jsoncons/ 提供 Python 值转换参考。
- ../jsoncons/ 提供 jsoncons::ojson 和 MessagePack，保留属性插入顺序。
- ../eigen-core-amalgamate/ 提供合并后的 Eigen 头文件。

## 实现约定

- C++17 核心代码维护在 `src/notshapely/include/`，可脱离 Python 使用。`src/notshapely/bindings/` 中的 nanobind 绑定负责接口导出、类型转换和生命周期管理。Python 包只重导出符号。
- 用定制的 Mapbox GeoJSON 存储数据，使用标准库的 variant 和 jsoncons 的有序 JSON。避免引入 RapidJSON 或 pybind11。属性用 `attr()` 读取，`attr(value)` 返回自身。坐标通过 `as_numpy()` 暴露为只读 float64 N×3 快照。
- 全局函数和对象接口共用 C++ 实现。几何运算接受 Geometry 和 Feature，几何结果返回 Mapbox 对象。Boost.Geometry 仅用于内部 XY 运算。按需生成并复用缓存，修改几何时通过 setter 替换节点，禁止原地修改已缓存的坐标。
- Geobuf 解码直接填充 Mapbox 容器，禁止通过 JSON 文本中转。文件与纯内存接口共用索引格式。pybind11-geobuf 仅用于跨库测试。

## 源码导入

构建不能依赖相邻仓库。导入上游源码时保留许可证，在 [依赖清单](docs/dependencies.md) 记录来源、版本和路径。先逐字节复制并独立提交，再单独提交适配和格式化。禁止格式化或直接修改 `src/notshapely/include/boost/` 和 `reference/shapely/` 中的上游快照。

## 分支合入

- 功能和修复分支合入 `main` 前必须通过测试，合入时必须 squash 为一个提交。使用 `gh pr merge --squash` 或 `git merge --squash`，禁止直接快进合入分支提交。

## 开发与验证

- 首次开发运行 `make lint_install` 安装 Git hook。提交前运行 `make lint` 和 `make test`，分发前运行 `make package`。
- 新增测试和基准只从 Python 侧调用。Shapely 差分用例放在 `tests/`，两边用相同 WKT 独立初始化，逐项比较结果。运行 `make benchmark` 验证性能。
- 修改绑定后检查构建自动生成的主模块与 extras 类型存根，确认 wheel 包含两份 `.pyi` 和 `py.typed`。
