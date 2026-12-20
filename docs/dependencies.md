# 源码版本（更新时先记录上游 SHA，原样导入后单独适配）
- ../eigen-core-amalgamate/ @ fb081626d60bd87a7e9cdd382ebbd5c5e6fd0130 — eigen-dst/Eigen
- ../headers/ @ a34a57024dfffd46cb93d5e594ce572f8ff497ff — include/mapbox
- ../pybind11-jsoncons/ @ c9facadefd8bfa81e09cae4c6a600d81f3d916de — src
- ../jsoncons/ @ 1d198d833d98ed6fa76ba106e78e11321c264f2d — include
- ../geobuf-cpp/ @ 7949fec8632ca3585d505aa9a31f97f4dfaa9965 — src/pybind11_geojson.cpp
- ../geobuf-cpp/ @ 7949fec8632ca3585d505aa9a31f97f4dfaa9965 — src/geobuf
- ../headers/ @ a34a57024dfffd46cb93d5e594ce572f8ff497ff — include/{mio,packedrtree.hpp}
- ../protozero/ @ c6ea615c70ba6cbad9fdb7f3e67632cf55ce0534 — include/protozero，替换原先来自 ../headers/ 的版本。许可证见 docs/licenses/protozero.md 和 protozero.from_folly。更新时在官方 mapbox/protozero 仓库执行 `git pull --ff-only`，完整同步头文件并用 `diff -qr` 核对。

## fast_float

- [fast_float](https://github.com/fastfloat/fast_float) v9.0.1，`../fast_float/` @ `dd25733fc73159330a883da357632ca517e17703`。原样导入 `include/fast_float/` 至 `src/notshapely/include/fast_float/`。构建只使用仓库内的头文件。
- 三份可选许可证随包保留在 `docs/licenses/fast_float.LICENSE-APACHE`、`fast_float.LICENSE-BOOST` 和 `fast_float.LICENSE-MIT`。
- 更新时核对版本和 SHA，完整替换头文件和许可证，用 `diff -qr ../fast_float/include/fast_float src/notshapely/include/fast_float` 核对，原始文件单独提交并排除格式化。
- WKT 在 `interchange.hpp` 调用 `fast_float::from_chars`。jsoncons 的本地适配集中在 `jsoncons/json_parser.hpp` 的 `read_decimal`，供有序 DOM 与流式读取共用。更新 jsoncons 后需要重新应用此适配。保留整数、超大数标签和属性顺序，浮点下溢保留带符号的零。回归测试见 `tests/test_interchange.py`。

## 算法和接口参考（构建时无需这些仓库）

- ../fast-crossing/ v0.2.1 @ 594e1479be7450b0006309ec00d28126848521b1 — [线段外包框、投影、裁剪和折线属性](https://github.com/cubao/fast-crossing/pull/31)、点与多边形、`src/quiver.hpp` 的局部米制坐标，与 `tf.lla2enu`、`tf.enu2lla` 的 `cheap_ruler=True` 路径对照。相关公式见 ../headers/ 的 `include/cubao/crs_transform.hpp`。
- ../pybind11_coordtransform/ v0.1.3 @ 070051f7027a2c120082417f453f5dbddb328c3a — `src/main.cpp` 的 WGS84 与 GCJ-02 近似模型。对照测试显式关闭上游的地域判断。
- 两组转换在 `src/notshapely/include/extras/coordinate_transforms.hpp` 中用 C++17 独立实现。两份参考仓库的许可证与随包提供的 `docs/licenses/pybind11-jsoncons` 逐字节相同。参考 wheel 和 mpmath 仅用于对照和基准。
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
- 从 `../boost/libs/<模块>/include/boost/` 原样导入 `src/notshapely/include/boost/`。共 55 个模块、4,425 个文件，模块版本由上述 Boost 主仓库提交的子模块记录固定。许可证见 `docs/licenses/LICENSE_1_0.txt`。
- 以完整 Geometry 为起点，递归收集头文件，保留各平台的条件包含。对根据编译器或宏选择文件的 Config、MPL、Preprocessor、FunctionTypes、NumericConversion 等模块保留完整头文件，并补齐 Math 的 Horner 模板。源码包包含这些文件，wheel 只包含编译产物、Python 接口及随包资源。
- 版本升级时在 `../boost` 初始化对应版本的子模块，更新 `scripts/vendor_boost.py` 中的 REVISION 和本文记录。以下命令分别生成独立副本和核对当前导入内容。生成目录下的 boost 目录必须尚不存在。

```sh
python3 scripts/vendor_boost.py ../boost build/boost-new
python3 scripts/vendor_boost.py ../boost src/notshapely/include --check
```

更新时用生成的 boost 目录完整替换旧目录，再执行核对命令。单独提交原始文件，禁止格式化。构建、测试和打包均无需相邻仓库或外部 Boost。检查源码分发包时，解压后可对其中的 include 目录执行相同的 `--check`。
