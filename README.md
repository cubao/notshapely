# notshapely

notshapely 是一个提供 Shapely 风格 API 的 Python 几何库。你可以直接对 Geometry 和 Feature 做平面运算，批量查询 NumPy 坐标，读写 GeoJSON、MessagePack 和 Geobuf，并在内存或文件中建立空间索引。

几何与有序属性存储在定制的 Mapbox GeoJSON 容器中。C++17 实现通过 nanobind 暴露给 Python，按需缓存 Boost.Geometry 运算对象。运行时依赖 NumPy，无需安装 Shapely 或 GEOS。

## 使用教程

[使用教程及 Shapely、pybind11-geobuf 迁移指南](src/notshapely/tutorial.md) 随 Python 包安装。运行 `python3 -m notshapely` 可在终端阅读，也可将原始 Markdown 保存到文件。

```sh
python3 -m notshapely > tutorial.md
```

## Shapely 风格的平面运算

```python
import notshapely as ns

poly = ns.from_wkt("POLYGON ((0 0, 3 0, 3 2, 0 2, 0 0))")
f = ns.Feature(poly)
assert f.geometry().area == ns.area(f) == 6
assert f.geometry().contains(ns.Point(1, 1))
assert ns.intersection(f, poly).equals(poly)
```

以下操作同时提供模块函数和对象接口。Feature 自动取其几何，构造结果返回独立的 Mapbox 几何，不携带原 Feature 的属性。运算使用 XY，原始 XYZ 坐标保留。首次运算按需生成 Boost 表示。`area`、`length`、`bounds` 和 `centroid` 各自按需缓存结果，同一几何重复读取为 O(1)。每次读取质心都会返回独立的 Point。替换坐标、替换几何或调用 `destroy_prepared` 后按需重建缓存，单独修改属性会保留缓存。

- 属性包括 area、length、bounds、centroid、convex_hull、envelope、is_empty、is_valid。
- 方法包括 distance、intersects、disjoint、contains、within、covers、covered_by、equals、intersection、union、difference、symmetric_difference。

常用度量、谓词、集合运算支持列表和 NumPy 对象数组广播。另有线性参考、缓冲区、空间索引、坐标变换、WKT、WKB、剖分和面覆盖操作。完整范围、参数差异及测试方法见 [Shapely 兼容性](docs/compatibility.md)。

```python
import notshapely as ns

sites = ns.points([0, 1, 2], [0, 1, 2])
region = ns.box(-0.5, -0.5, 1.5, 1.5)
assert ns.contains(region, sites).tolist() == [True, True, False]
tree = ns.STRtree(sites)
assert tree.query(region, predicate="contains").tolist() == [0, 1]
assert ns.from_wkb(region.wkb).equals(region)
```

## Google Polyline

`ns.to_polyline` 和 `g.to_polyline()` 接受 Point、LineString 或包装它们的 Feature。默认按 Google 二维格式输出，`precision` 默认为 5。需要保留 Z 时，编解码两端都要提供 `z_precision`。两种精度分别取 0 到 11 的整数。

```python
import notshapely as ns

line = ns.LineString([(121.473701, 31.230401, 4.25), (121.474, 31.231, -2.5)])
options = dict(precision=6, z_precision=2)
text = line.to_polyline(**options)
assert ns.from_polyline(text, **options).coordinates() == line.coordinates()
```

二维串按 Y、X 顺序写入。三维串使用本库的 Y、X、Z 扩展，只能与约定相同的解码器互读。串中不记录维度、精度或 CRS。详见[使用教程](src/notshapely/tutorial.md#google-polyline)。

## 局部坐标和 GCJ-02

`notshapely.extras` 提供四个转换函数，接收单点、末维为 2 或 3 的坐标数组，也可以传入几何、Feature 或 FeatureCollection。函数返回新数组或新对象。对象上的同名方法更新自身并返回 `self`。

```python
import numpy as np
import notshapely as ns
from notshapely import extras as tf

lla = np.array([[121.5, 31.2, 14.2], [121.505, 31.223, 84.5]])
anchor = lla[0]
enu = tf.lla2enu_cheap(lla, anchor_lla=anchor)
np.testing.assert_allclose(tf.enu2lla_cheap(enu, anchor), lla)

fc = ns.FeatureCollection([ns.Feature(ns.LineString(lla), {"id": 7})])
local = tf.lla2enu_cheap(fc, anchor)
local.enu2lla_cheap(anchor).wgs84_to_gcj02().gcj02_to_wgs84()
np.testing.assert_allclose(local.as_numpy(), fc.as_numpy(), rtol=0, atol=1e-10)
```

经纬度按经度、纬度排列。局部 ENU 用锚点处的比例换算为东、北、上三个方向的米数，适合小范围使用。GCJ-02 转换逐点计算，不判断是否在中国境内，保留原有 Z。详见[转换约定](src/notshapely/tutorial.md#局部坐标和-gcj-02)和[精度复测](docs/coordinate-transforms.md)。

## GeoJSON 与 Geobuf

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

to_json()/from_json() 使用字符串，to_msgpack()/from_msgpack() 和 to_geobuf()/from_geobuf() 使用 bytes。文件 load()/dump() 支持 .json、.geojson、.mpk、.msgpack、.pbf 和 .geobuf。Geobuf 使用统一坐标维度，默认最多保留八位小数，数字 ID 沿用 pybind11-geobuf 的 int64 编码。LinearRing 作为多边形环使用，Geobuf 没有独立环类型。空间查询返回包围盒相交的要素序号。

### 逐帧更新坐标

Geometry、Feature 和 FeatureCollection 都支持以下对象方法。它们更新自身并返回 `self`，保留要素 ID、属性和集合结构。绝对位姿可以共用一份初始快照，避免逐帧累积变换。

```python
import numpy as np
import notshapely as ns

fc = ns.FeatureCollection([ns.Feature(ns.Point(1, 2, 3), {"name": "a"})])
xyz = fc.as_numpy()
for dx in (1, 2, 3):
    T = np.eye(4)
    T[0, 3] = dx
    fc.set_coordinates(xyz @ T[:3, :3].T + T[:3, 3])
    data = fc.to_geobuf(precision=3, only_xy=True)
```

- `obj.set_coordinates(a)` 按 `as_numpy()` 顺序写入有限的 N×2 或 N×3 坐标，列数决定 XY 或 XYZ。行数必须匹配，包含环的闭合点，调用方需保持首尾一致。全局 `ns.set_coordinates(obj, a)` 对单个对象返回副本，对普通二维几何沿用 Shapely 的规则，忽略第三列。
- `obj.affine(T)` 和 `obj.transform(T)` 都将当前坐标作为齐次列向量左乘 4×4 矩阵，最后一行必须为 `[0, 0, 0, 1]`。连续调用会累积变换。
- `obj.transform(lambda pt: pt + [1, 2, 3])` 逐点传入形状为 `(3,)` 的 NumPy 数组，返回三元向量。矩阵和回调都将 XY 的 Z 视为 0，生成非零 Z 时将该几何升为 XYZ。全局 `ns.transform` 仍使用数组回调。
- `obj.custom_properties()` 读取当前层的扩展属性副本，`obj.custom_properties({"source": "gps"})` 替换整组扩展属性。Feature 的 `properties()` 和 `id()` 独立保存。JSON、MessagePack 和 Geobuf 均保留扩展属性。坐标更新不会重算用户提供的 `bbox`。读取完整要素请用 `from_json`，全局 `ns.from_geojson` 只取几何。

### Geobuf 精度和纯内存索引

```python
import notshapely as ns

f = ns.Feature(ns.Point(1, 2, 3)).id(7)
fc = ns.FeatureCollection([f])
data = fc.to_geobuf(precision=7, round_z=2)
idx = ns.GeobufIndex.indexing(data)
assert isinstance(idx, bytes)
index = ns.GeobufIndex()
index.init(idx, data)
assert index.decode_feature_of_id("7").id() == 7
```

`to_geobuf` 和 `dump` 的关键字参数为 `precision=8`、`only_xy=False` 和 `round_z=None`。precision 是小数位数上限，取值 0 到 18，坐标缩放后超出可编码范围会报错。only_xy 丢弃 Z，round_z 在编码前单独舍入 Z。独立的 `ns.Encoder(max_precision=10**6)` 与 pybind11-geobuf 一样接受十进制缩放倍数，可传入几何、要素、集合或字典。Geobuf 使用统一维度，混合维度可能补零。跨库测试比较解码值，属性顺序与编码字节可能不同。

`GeobufIndex.indexing_bytes(data)` 和单参数 `indexing(data)` 等价。只用索引查询时可调用 `init(idx)`，随机解码时使用 `init(idx, data)`，C++ 保存数据副本。文件版仍可使用 mmap_init。

## 批量点查询与空间索引

`contains_xy(poly, xy)` 和 `intersects_xy(poly, x, y)` 支持 NumPy 坐标。前者排除边界，后者包含边界。多边形首次查询时按 Y 区间缓存边，后续查询复用。修改几何或调用 `destroy_prepared` 会清除缓存。

```python
from notshapely.extras import Flatbush, RBush

items = [(0, 0), (2, 2, 4, 4)]
fixed = Flatbush.load(items)
assert fixed.search((1, 1, 3, 3)) == [1]
assert Flatbush.from_bytes(fixed.data).neighbors(0, 0, 1) == [0]

dynamic = RBush().load(items)
dynamic.insert((5, 5)).remove(items[0])
assert dynamic.search((3, 3)) == [items[1]]
```

两个索引都接受点、外包框、Geometry 和 Feature。查询按插入时的二维外包框计算，相交包括接触，最近邻按到框的距离排序，同距离按插入顺序返回。对象的几何发生变化时，Flatbush 需要重建。使用 RBush 时，在修改前删除原条目，修改后重新插入。精确几何关系需对候选项另行判断。

- Flatbush 返回从零开始的插入编号。也可预设容量，用 `add` 或 `add_all` 填充，未填满时用 `trim()`，再 `finish()`。二进制读写支持 Flatbush v3 Float64，读取时从叶节点重建索引。
- RBush 保留原始对象，内部合并多棵 PackedRTree，删除时过滤失效条目并定期重建。结构和遍历顺序可能与 JS 不同。`to_json()` 返回包含原始对象的树形字典，传给 `from_json()` 可恢复。要与 JS 交换 JSON，请使用带 minX、minY、maxX、maxY 的可序列化字典。

## 开发与验证

运行时支持 Python 3.9 及以上版本，依赖 NumPy。开发时准备 uv、CMake 和 C++17 编译器。源码包内置 Boost.Geometry 及其所需的 Boost 1.93.0 头文件，并使用随包提供的 fast_float 9.0.1 解析 WKT 和 JSON 浮点数。

用 `make build` 在 .venv 中安装可编辑包，`make test` 运行 Python 测试。安装 pybind11-geobuf 后会额外运行跨库测试。用 `make package` 生成 sdist 和 wheel，`make install` 安装 wheel。用 `make format` 和 `make lint` 格式化和检查代码。

首次开发执行 `make lint_install` 安装 Git hook。`make lint` 和 `make format` 都通过 pre-commit 检查并格式化全仓，有自动改动时检查退出非零，复核后重跑。执行 `make benchmark` 比较冷、热缓存及 Shapely 的耗时。基准分别报告索引构建和查询耗时，取七轮中位数。`make benchmark_gometry` 另行安装可选依赖，验证平面接口和 Polyline 互读。最新的[平面性能对比](docs/planar-performance.md)覆盖点索引、批量距离判断、范围和几何读写，另有 [0.3.0 基准记录](docs/gometry-0.3.0.md)。

`make benchmark_fast_crossing` 对照 fast-crossing 0.2.1、Shapely 和 gometry。见[折线窗口查询、裁剪与投影](docs/line-performance.md)，其中分别记录了首次查询、第二次建索引和预热后的耗时。可用 `FAST_CROSSING=/path/to/wheel.whl` 指定本地构建的对照包。

C++ 使用 src/notshapely/include 作为包含目录，入口为 api.hpp、polyline.hpp 和 geobuf/index.hpp。独立示例见 tests/native.cpp。依赖版本见 [依赖清单](docs/dependencies.md)。

### 类型提示和持续集成

构建时 nanobind 递归生成 `notshapely/_core/__init__.pyi` 和 `extras.pyi`，与 `py.typed` 一起安装。GitHub Actions 在主分支和 PR 上运行格式检查、三平台安装与测试。手动运行 Wheels 或推送 v 开头的标签会生成源码包和 wheel 构件，默认不发布。

### Pyodide 和 WebAssembly

运行 `make pyodide_wheel`，用 uv 和 Pyodide 的交叉编译工具链在 `dist/` 下生成 `*wasm32.whl`。默认使用 Python 3.12，对应 Pyodide 0.27.8 和 ABI `2024_0`。可用 `make pyodide_wheel PYODIDE_PYTHON=3.13` 选择其他 Python 版本。构建时用 SDK 的 Node.js 运行目标解释器，为 WebAssembly 扩展生成与原生包相同的类型存根。

浏览器中用与 wheel 匹配的 Pyodide 运行时。下面示例假定网页和 `dist/` 由同一 HTTP 服务提供，网页已引入 Pyodide 0.27.8。

```js
const pyodide = await loadPyodide();
await pyodide.loadPackage("numpy");
await pyodide.loadPackage("./dist/notshapely-0.4.0-cp312-cp312-pyemscripten_2024_0_wasm32.whl");
console.log(pyodide.runPython("import notshapely as n; n.box(0, 0, 3, 4).area")); // 12
```

PR 的 Wheels 工作流会构建源码包和 Pyodide wheel，安装后验证 NumPy 几何、空间索引、Geobuf、Polyline、坐标转换和类型存根。可从工作流下载 `wheels-pyodide`，按 Python 版本和 Pyodide ABI 选择对应文件。

### 发布到 PyPI

首次发布前，在 PyPI 为 `notshapely` 配置 Trusted Publisher，仓库填 `cubao/notshapely`，工作流文件填 `wheels.yml`，环境填 `pypi`。用 `gh auth login` 登录 GitHub CLI，确认远端 `main` 上的 `pyproject.toml` 版本和测试结果后，在仓库根目录执行以下命令。

```sh
make release_to_pypi
```

该命令通过 [GitHub CLI](https://cli.github.com/manual/gh_workflow_run) 触发远端 `main` 的 [Wheels 工作流](https://github.com/cubao/notshapely/actions/workflows/wheels.yml)，等同于在 Actions 中选择 `main` 并勾选 `publish`。CI 构建源码包、三平台原生 wheel 和 Pyodide wheel，检查通过后上传。命令返回时仅表示已提交任务，发布进度可用 `gh run list --workflow wheels.yml --branch main --limit 1` 查看。未推送的本地改动不会随包发布。

为已有版本只补发 manylinux2014 wheel 时，运行 `make release_to_pypi MANYLINUX2014_ONLY=true`。源码包仍会检查但不会上传。重复发布会跳过 PyPI 已存在的同名文件。仅补充同版本缺少的平台包时可复用版本号，修改包代码时必须升级版本。

Linux x86-64 的 CPython 3.9–3.13 另提供 manylinux2014（glibc 2.17 及以上）包，适用于 Ubuntu 16.04 上另行安装的受支持 Python。建议用 `python -m pip install --only-binary=:all: notshapely` 安装，让 pip 选取兼容的 NumPy wheel，避免在旧系统上编译 NumPy。CPython 3.14 的 NumPy 官方 x86-64 wheel 要求 glibc 2.27 及以上。

## 开发参考仓库

- ../shapely/ 提供 API 与行为参考。
- ../boost/ 提供 Boost.Geometry 头文件，导入后保持原样。
- ../geobuf-cpp/ 提供 pybind11-geobuf 的 fluent API、编解码和索引。
- ../headers/ 提供上述项目通过 cubao_headers 使用的 Mapbox XYZ、mio 和 packedrtree。
- ../protozero/ 提供官方 Geobuf 编解码依赖，版本见 docs/dependencies.md。
- ../fast-crossing/ 和 ../headers/ 提供点在多边形内判断的实现参考。
- ../fast-crossing/ 的 cheap-ruler 模式和 ../pybind11_coordtransform/ 提供坐标转换参考。
- ../flatbush/ 和 ../rbush/ 提供空间索引接口参考，C++ 实现复用 packedrtree.hpp。
- ../pybind11-jsoncons/ 提供 Python 值转换参考。
- ../jsoncons/ 提供 jsoncons::ojson 和 MessagePack，保留属性插入顺序。
- ../fast_float/ 提供 WKT 和 JSON 的浮点数解析头文件。
- ../pkgs/gometry/ 提供平面几何及 Google Polyline 的接口和行为参考。
- ../eigen-core-amalgamate/ 提供合并后的 Eigen 头文件。
