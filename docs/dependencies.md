# 源码版本（更新时先记录上游 SHA，原样导入后单独适配）
- ../eigen-core-amalgamate/ @ fb081626d60bd87a7e9cdd382ebbd5c5e6fd0130 — eigen-dst/Eigen
- ../headers/ @ a34a57024dfffd46cb93d5e594ce572f8ff497ff — include/mapbox
- ../pybind11-jsoncons/ @ c9facadefd8bfa81e09cae4c6a600d81f3d916de — src
- ../jsoncons/ @ 1d198d833d98ed6fa76ba106e78e11321c264f2d — include
- ../geobuf-cpp/ @ 7949fec8632ca3585d505aa9a31f97f4dfaa9965 — src/pybind11_geojson.cpp
- ../geobuf-cpp/ @ 7949fec8632ca3585d505aa9a31f97f4dfaa9965 — src/geobuf
- ../headers/ @ a34a57024dfffd46cb93d5e594ce572f8ff497ff — include/{mio,packedrtree.hpp}
- ../protozero/ @ c6ea615c70ba6cbad9fdb7f3e67632cf55ce0534 — include/protozero，替换原先来自 ../headers/ 的版本。许可证见 docs/licenses/protozero.md 和 protozero.from_folly。更新时在官方 mapbox/protozero 仓库执行 `git pull --ff-only`，完整同步头文件并用 `diff -qr` 核对。

## 算法和接口参考（构建时无需这些仓库）

- ../fast-crossing/ @ 73d4452087457b8a1f7189efacbceb1dd2b944c7 — 点与多边形
- ../flatbush/ @ 0701b9d186499d73fee1ddfcb1f1e0e873de052d — 静态索引和 v3 二进制格式
- ../rbush/ @ e59712716a84dda2e31f9b471b32faa178d8056f — 动态索引和 JSON 结构

## Shapely 测试来源

- ../shapely/ @ 243d410180d4b1a79464ad057b50348659ef966d — src/shapely/tests 和 LICENSE.txt 原样保存在 reference/shapely/，包含 legacy 数据文件。更新时从相邻仓库用 git archive 导入跟踪文件，并单独提交。测试适配器放在 tests/，保留上游原文。

## 更新方式

核对相邻仓库的 git rev-parse HEAD 和 git ls-remote origin HEAD。jsoncons 上游为 https://github.com/danielaparker/jsoncons ，本次从 pybind11-jsoncons 随附版本更新到上列上游提交，替换 include/jsoncons 与 include/jsoncons_ext 两棵目录。下次更新也应完整替换，并核对许可证、记录新旧 SHA、独立提交、执行 make test 和 make package。

Mapbox 保留原始 XYZ 容器，变体与属性层改用标准库和 ojson。旧 pybind11 绑定、RapidJSON 和 Geobuf 原始文件保留在导入提交中，当前实现按原有协议用 protozero 读写。Eigen 合并文件来自 eigen-dst，许可说明来自同仓库 eigen-src/COPYING.*。

## Boost.Geometry

- ../boost/ boost-1.93.0 @ 7b29ce9925907d4aa7c464f17207b49dd1c02d76
- libs/geometry @ f39de8c30322067d0ed2c99b52ab9a140ea53c66
- 仅复制 libs/geometry/include/boost 至 src/notshapely/include/boost，许可证为 docs/licenses/LICENSE_1_0.txt。更新时完整替换、用 diff -qr 校验并单独提交，禁止格式化。
- CMake 优先使用仓库中的 Geometry。其他依赖头由构建环境的 boost-headers 1.85.0.post1 提供，不随 wheel 分发。两者版本不同，升级时需重新验证编译和 Shapely 对标用例。
