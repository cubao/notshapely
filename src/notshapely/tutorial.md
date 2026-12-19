# notshapely 使用与 Shapely 迁移指南

notshapely 用 Shapely 风格的 Python API 做平面几何计算，也能直接读写带属性的 GeoJSON 要素。它用 Mapbox 容器保存数据，用 Boost.Geometry 和 C++17 算法计算，通过 nanobind 提供 Python 接口。运行时需要 NumPy，无需安装 Shapely 或 GEOS。

## 1. 安装和快速上手

使用 Python 3.9 或更高版本。用同一个解释器安装和运行。最后一条命令可以把这份离线教程保存到文件。

```sh
python3 -m pip install notshapely
python3 -m notshapely
python3 -m notshapely > tutorial.md
```

下面每个 Python 示例都可以独立运行。先用 WKT 创建一个矩形，判断点的位置，再计算两个区域的交集。

```python
import notshapely as ns

region = ns.from_wkt("POLYGON ((0 0, 4 0, 4 3, 0 3, 0 0))")
assert region.area == ns.area(region) == 12
assert region.contains(ns.Point(1, 1))
edge = ns.Point(0, 1)
assert not region.contains(edge) and region.covers(edge)

part = ns.intersection(region, ns.box(2, 1, 5, 4))
assert part.area == 4
assert ns.from_wkb(part.wkb).equals(part)
```

平面运算使用 XY。距离单位与输入坐标一致，面积用该单位的平方。经纬度数据要算米或平方米时，请先投影。小范围可用 `extras.lla2enu_cheap` 近似换算。`set_srid` 只设置标识，其他坐标转换可用 `transform` 配合你选择的转换函数。

## 2. 从 Shapely 迁移

以 Shapely 2.2.0 为对照。建议先替换导入，再用相同 WKT 在两边独立创建几何，最后迁移数组、索引和文件格式。已有 Shapely 对象可经 WKB 或 Geo Interface 转换。

| 原来的写法或习惯 | 在 notshapely 中的做法 |
| --- | --- |
| `import shapely as sh` | 改成 `import notshapely as sh`，优先使用顶层函数 |
| `from shapely.geometry import Point, shape, mapping` | 改用 `from notshapely.geometry import Point, shape, mapping` |
| `from shapely.strtree import STRtree` | 改用 `from notshapely.strtree import STRtree` 或 `ns.STRtree` |
| `shapely.wkt.loads(text)`、`shapely.wkb.loads(data)` | `ns.from_wkt(text)`、`ns.from_wkb(data)`，输出用 `to_wkt`、`to_wkb` |
| `shapely.ops.unary_union(items)` | `ns.union_all(items)` 或 `ns.unary_union(items)` |
| `line.interpolate(d)`、`line.project(p)` | 保留方法调用，或使用 `ns.line_interpolate_point(line, d)`、`ns.line_locate_point(line, p)` |
| `shapely.prepared.prep(g)` | 调用 `ns.prepare(g)`，继续使用原对象 g。返回值为 None |
| 假定几何不可变，可长期用作字典键 | 这里的几何可修改。用稳定的 ID 做键，修改后更新外部索引 |
| 使用 `shapely.ops`、`affinity`、`plotting` 或 GEOS 专有接口 | 逐项检查顶层函数。坐标编辑可用 `transform`。子模块、别名、绘图及异常类没有全面对应 |
| 使用 NumPy ufunc 的关键字 | 常用函数支持广播。逐个核对 `out`、`where`、`indices`、`axis` 和 `grid_size`，可用 `help(ns.union_all)` 查看本机签名 |

下面的对照示例需要额外安装 Shapely。旧对象转入用 `ns.from_wkb(old.wkb)`，转出用 `sh.from_wkb(new.wkb)`。对于有 SRID 的数据，写出时显式使用 `include_srid=True` 和扩展 WKB。

```python
import math
import shapely as sh
from shapely.geometry import mapping
import notshapely as ns

text = "LINESTRING (0 0, 3 4, 6 4)"
old, new = sh.from_wkt(text), ns.from_wkt(text)
assert math.isclose(sh.length(old), ns.length(new))
assert ns.from_wkb(old.wkb).equals(new)
assert sh.from_wkb(new.wkb).equals(old)
assert ns.shape(mapping(old)).equals(new)
assert new.interpolate(5).equals(ns.Point(3, 4))
```

迁移验收时，先比较几何类型、空值和拓扑关系，再按数据精度比较坐标与度量。环起点、方向、分块顺序、等距候选顺序可能不同。用 `equals` 比较拓扑，用 `equals_exact(a, b, tolerance=1e-8, normalize=True)` 比较规范化后的坐标结构。单独检查 Z、SRID 和业务属性。不要仅比较 WKT 字符串。

## 3. 几何、要素与属性

Geometry 表示几何。Feature 还保存 ID 和有序属性。FeatureCollection 保存要素序列。几何函数自动提取 Feature 的几何，计算结果不继承原属性。需要保留属性时，把结果写回要素，或新建 Feature。

```python
import notshapely as ns

site = ns.Feature(ns.Point(1, 2, 3), {"name": "上海"}).id(7)
assert site.geometry().x == 1
assert ns.distance(site, ns.Point(1, 2)) == 0

props = site.properties()
props["active"] = True
site.properties(props).geometry(ns.Point(3, 4, 5))
fc = ns.FeatureCollection([site])
assert len(fc) == 1 and fc[0].id() == 7
assert ns.FeatureCollection().from_json(fc.to_json())[0].properties() == props
```

访问器无参读取，传值设置并返回自身，例如 `f.id()` 和 `f.id(7)`。`geometry()`、`properties()` 和 `features()` 返回快照，修改副本后要显式写回。几何 setter 自动使内部运算缓存失效。只改业务属性可继续复用缓存。

| 要保存的内容 | 写出 | 读入 |
| --- | --- | --- |
| 纯几何 | `g.wkt`、`g.wkb`、`g.wkb_hex` | `ns.from_wkt(text)`、`ns.from_wkb(data)` |
| Geo Interface 几何字典 | `ns.mapping(g)` | `ns.shape(obj)` |
| GeoJSON 几何文本 | `ns.to_geojson(g)` | `ns.from_geojson(text)` |
| Google Polyline | `ns.to_polyline(g, precision=5)` | `ns.from_polyline(text, precision=5)` |
| 含属性和 ID 的完整对象 | `f.to_dict()`、`f.to_json()` | `ns.GeoJSON(d)`、`ns.Feature().from_json(text)` |
| MessagePack 或 Geobuf 字节 | `fc.to_msgpack()`、`fc.to_geobuf()` | `ns.FeatureCollection().from_msgpack(data)`、`ns.FeatureCollection().from_geobuf(data)` |

**保留属性时使用对象的序列化方法。** `ns.to_geojson(feature)`、`ns.mapping(feature)` 和 WKT/WKB 只输出几何。类型未知可用 `ns.GeoJSON()` 接收。文件方法 `obj.dump(path)`、`ns.GeoJSON().load(path)` 根据 .json、.geojson、.mpk、.msgpack、.pbf 或 .geobuf 选择格式。

### Google Polyline

输入为 Point、LineString 或包含它们的 Feature。坐标按本库习惯传入 X、Y，标准二维串按 Y、X 写入差值。经纬度数据中 X 为经度，Y 为纬度。本库不做坐标转换或经纬度范围校验。空点和空线都编码为空串。解码空串得到空 LineString，单个坐标得到 Point，其余得到 LineString。

```python
import notshapely as ns

line = ns.LineString([(-120.2, 38.5), (-120.95, 40.7), (-126.453, 43.252)])
encoded = ns.to_polyline(line)
assert encoded == "_p~iF~ps|U_ulLnnqC_mqNvxq`@"
assert ns.from_polyline(encoded).coordinates() == line.coordinates()

route = ns.Feature(ns.LineString([(121.473701, 31.230401, 4.25), (121.474, 31.231, -2.5)]))
options = dict(precision=6, z_precision=2)
text = route.to_polyline(**options)
assert ns.from_polyline(text, **options).coordinates() == route.geometry().coordinates()
```

- `precision` 控制 X、Y 的小数位数，默认 5。默认不编码 Z。指定 `z_precision` 时，非空输入必须有 Z，各点依次写入 Y、X、Z 的差值。Z 保留输入单位。这是本库的三维扩展，Google 和 gometry 互操作使用二维模式。
- 两项精度均可设为 0 到 11 的整数。先乘以 10 的相应次幂，再舍入到最近整数，正好一半时向正无穷舍入。精度为 0 时，-0.5 取 0，0.5 取 1。量化会损失精度，缩放后的值超过双精度能连续表示的整数范围时，相邻量化值可能无法区分。
- 字符串不携带版本、维度或精度。解码时要传入相同的参数，参数不匹配有时也能解出坐标。编码拒绝非有限值和超出 int64 范围的缩放值或差值。非法字符、截断、超长分组和累加溢出会触发 `ValueError`。

## 4. 坐标、数组和批量运算

```python
import numpy as np
import notshapely as ns

sites = ns.points([0, 1, 3], [0, 1, 2])
region = ns.box(0, 0, 2, 2)
assert ns.contains(region, sites).tolist() == [False, True, False]
xy = ns.get_coordinates(sites)
assert ns.intersects_xy(region, xy).tolist() == [True, True, False]
assert ns.contains_xy(region, xy[:, 0], xy[:, 1]).sum() == 1

line = ns.LineString([(0, 0), (3, 4)])
xyz = line.as_numpy()
assert xyz.shape == (2, 3) and not xyz.flags.writeable
shifted = ns.transform(line, lambda a: a + np.array([10, 0]))
assert shifted.bounds == (10, 0, 13, 4)
kind, coords, offsets = ns.to_ragged_array([line, shifted])
assert ns.from_ragged_array(kind, coords, offsets)[1].equals(shifted)
```

- `as_numpy()` 返回只读 float64 N×3 快照，二维数据补零，复合对象按顺序展开。需要可写数组时用 `.copy()`。需要保留分段和环时用 ragged array 的 offsets。
- `get_coordinates` 默认返回 N×2。指定 `include_z=True` 时缺失 Z 填 NaN，`return_index=True` 可追踪来源。保留 Z 做变换时也要显式传 `include_z=True`。
- `set_coordinates` 对单个几何返回新对象，对 NumPy 对象数组可能原地替换元素。要保留原数组，先复制数组。Geometry、Feature 和 FeatureCollection 都可用 `obj.set_coordinates(xy_or_xyz)` 按快照顺序更新自身。行数需匹配，包含环的闭合点。
- `contains_xy` 对面排除边界，`intersects_xy` 包含边界。重复查询同一多边形时复用边缓存。可用 `prepare` 预热、`is_prepared` 检查、`destroy_prepared` 清除。本库的缓存实现与 GEOS 有别。
- `None` 表示缺失，`ns.Point()` 表示空点。分别用 `is_missing` 和 `is_empty` 检查。读取空点坐标会抛出 ValueError。解析无效 WKT/WKB 时默认抛错，可用 `on_invalid="ignore"` 返回 None。

### 局部坐标和 GCJ-02

四个函数都在 `notshapely.extras` 中。坐标以 X、Y 或 X、Y、Z 排列，支持单个向量或任意 `(..., 2)`、`(..., 3)` 数组。返回相同形状的独立 float64 数组。对 Geometry、Feature、FeatureCollection 调用函数会得到转换后的副本，直接调用对象方法则更新自身并返回 `self`。

```python
import numpy as np
import notshapely as ns
from notshapely import extras as tf

route = ns.LineString([[121.5, 31.2, 14.2], [121.505, 31.223, 84.5]])
anchor = route.as_numpy()[0]
fc = ns.FeatureCollection([ns.Feature(route, {"name": "A"}).id(7)])
local = tf.lla2enu_cheap(fc)
np.testing.assert_allclose(local.as_numpy()[1], [476.52178564, 2550.07688581, 70.3])
assert local.enu2lla_cheap(anchor_lla=anchor) is local
np.testing.assert_allclose(local.as_numpy(), fc.as_numpy())
assert local[0].id() == 7 and local[0].properties() == {"name": "A"}

lng, lat = tf.wgs84_to_gcj02(121.473701, 31.230401)
np.testing.assert_allclose(tf.gcj02_to_wgs84(lng, lat), [121.473701, 31.230401],
                           rtol=0, atol=1e-10)
gcj = tf.wgs84_to_gcj02(route)
np.testing.assert_array_equal(gcj.as_numpy()[:, 2], route.as_numpy()[:, 2])
np.testing.assert_allclose(gcj.gcj02_to_wgs84().as_numpy(), route.as_numpy(),
                           rtol=0, atol=1e-10)
```

- `lla2enu_cheap(llas, anchor_lla=None)` 按锚点纬度计算固定比例，将经纬度差换算为向东和向北的米数。经度在前，纬度在后，单位为度。高程按米相减。省略锚点时，整次调用共用第一个非空坐标，跨 Feature 也不重置。跨批次比较时请明确传入同一个锚点。
- `enu2lla_cheap(enus, anchor_lla)` 使用同一锚点还原。锚点可用非空 Point、二元或三元向量，省略高程时按零处理。二维输入保持二维。局部近似不处理地球曲率随位置的变化，也不自动跨越 180° 经线。锚点纬度必须在南北两极之间。
- `wgs84_to_gcj02` 和 `gcj02_to_wgs84` 还接受分开的 `lng, lat` 参数，返回二元组。两者都保留 Z，对所有点应用近似公式，**没有境内判断**。逆向通过迭代求解，往返误差只衡量公式的数值一致性。该模型在极点无定义，靠近极点时反解可能不唯一。
- 转换保留几何结构、各部件的维度、ID、属性和附加字段。SRID、存储在属性里的坐标以及外部提供的 `bbox` 不会自动更新。对象的新坐标会使内部几何缓存失效，已有快照和索引保持原数据。非有限值、无效锚点或逆向无法收敛会抛出 `ValueError`，原对象保持不变。

## 5. 如何选空间索引

| 索引 | 适合的任务 | 查询结果 |
| --- | --- | --- |
| STRtree | 固定几何集合，按空间谓词筛选或查最近几何 | 原输入序号 |
| extras.Flatbush | 批量建树、保存和加载静态外包框索引 | 插入序号 |
| extras.RBush | 需要动态插入、删除对象 | 原对象 |
| GeobufIndex | 按范围、序号或 ID 读取已编码的要素 | 候选序号集合，按需解码 |

```python
import notshapely as ns
from notshapely.extras import Flatbush, RBush

points = [ns.Point(1, 1), ns.Point(3, 3)]
region = ns.box(0, 0, 2, 2)
tree = ns.STRtree(points)
assert tree.query(region, predicate="contains").tolist() == [0]
assert tree.nearest(ns.Point(3.1, 3)) == 1

fixed = Flatbush.load(points)
assert Flatbush.from_bytes(fixed.data).search(region.bounds) == [0]
dynamic = RBush().load(points)
dynamic.remove(points[0]).insert((5, 5))
assert not dynamic.collides(region.bounds)
```

STRtree 按构建时的快照查询。谓词方向是“查询几何对树中几何”，例如上面的区域包含树中的点。数组查询返回两行序号，分别对应查询输入和树内对象。用 `query_nearest(return_distance=True)` 同时取距离。更新几何后需重建树。

Flatbush 与 RBush 接受点、外包框、Geometry 和 Feature。`search`、`collides` 包含边界接触，`neighbors` 按点到框的距离排序。精确几何关系需再做谓词判断。Flatbush 也支持 `add`、`add_all` 和 `finish`，容量未满先 `trim()`。二进制格式支持 Flatbush v3 Float64。RBush 修改对象前先删除，修改后重新插入。用 `to_json()`、`from_json()` 交换树形字典，叶子对象需自行保证能序列化。

## 6. Geobuf 精度和随机读取

```python
import notshapely as ns

fc = ns.FeatureCollection([
    ns.Feature(ns.Point(1.12345678, 2, 3.456), {"name": "A"}).id(7),
    ns.Feature(ns.Point(8, 9, 1), {"name": "B"}).id(8),
])
data = fc.to_geobuf(precision=7, round_z=2)
idx = ns.GeobufIndex.indexing(data)
index = ns.GeobufIndex()
index.init(idx, data)
hits = index.query([0, 0], [3, 3])
assert hits == {0}
assert index.decode_features(sorted(hits))[0].geometry().z == 3.46
assert index.decode_feature_of_id("7").properties()["name"] == "A"
```

- `to_geobuf` 和 `dump` 支持 `precision=8`、`only_xy=False`、`round_z=None`。precision 是最大小数位数（0 到 18），过大的缩放坐标会溢出。only_xy 丢弃 Z，round_z 单独舍入 Z。整份数据共用维度，混合维度可能补零。LinearRing 没有独立的 Geobuf 类型。
- 与 pybind11-geobuf 交换数据时，`Encoder(max_precision=10**6).encode(obj)` 接受十进制缩放倍数，默认上限是六位小数。`Decoder().decode(data)` 返回本库对象。比较解码值时留意精度、Z 和属性顺序，编码字节可能不同。
- `indexing_bytes(data)` 与 `indexing(data)` 都返回 bytes。仅查询候选序号可用 `init(idx)`。按序号调用 `decode_feature(i)` 或按字符串 ID 解码需提供匹配的数据，`init(idx, data)` 保存数据副本。数据重新编码后需重建索引。
- 大文件可用 `ns.GeobufIndex.indexing("sites.pbf", "sites.idx")` 建索引，再用 `index.mmap_init("sites.idx", "sites.pbf")` 映射读取。注意这两个方法的参数顺序。

## 7. 从 pybind11-geobuf 迁移

以下对照使用 pybind11-geobuf 0.2.6，旧包记作 `gb`，notshapely 记作 `ns`。两边都支持链式设置、Geobuf 字节流、文件索引和按 ID 解码。跨库传递数据时用字节或 Python 字典，两个扩展的 C++ 对象不能直接互换。

| pybind11-geobuf | notshapely 中的对应写法与差异 |
| --- | --- |
| `gb.geojson.Feature()`、`gb.geojson.FeatureCollection()` | `ns.Feature()`、`ns.FeatureCollection()`。类型在顶层，`geometry()`、`properties()`、`id()` 沿用无参读、传值写的方式 |
| `gb.geojson.GeoJSON().from_rapidjson(gb.rapidjson(d))` | 字典用 `ns.GeoJSON(d)`，JSON 字符串用 `ns.GeoJSON().from_json(text)`。有序属性由 jsoncons 保存 |
| `obj.to_rapidjson()` | 按用途选 `obj.to_dict()`、`obj.to_json()` 或 `obj.to_msgpack()`，无需 RapidJSON 包装对象 |
| `obj.to_geobuf(precision=8, only_xy=False, round_z=None)` | 这三个关键字可原样使用。两边的 `Encoder(max_precision=10**8)` 都用缩放倍数；需要八位时显式传入，避免与独立编码器的六位默认上限混淆 |
| `gb.Decoder().decode(data)` 返回 JSON 文本 | `ns.Decoder().decode(data)` 和 `decode_to_geojson(data)` 返回对象。需要文本再调用 `.to_json()`。已知类型时可用 `ns.Feature().from_geobuf(data)` |
| `as_numpy()` 可写视图和 `to_numpy()` 副本 | 统一为只读 `as_numpy()` 快照。可写副本用 `.copy()`，编辑后显式写回，或用 `set_coordinates` |
| `fc.append(f)`、`fc.extend(items)` 等容器方法 | 用列表批量构造 `ns.FeatureCollection(items)`，或读取 `items = fc.features()`，编辑列表后调用 `fc.features(items)` |
| `feature.bbox()`、平移和缩放等对象方法 | 外包框用 `feature.bounds`。用 `feature.affine(T)` 左乘 4×4 仿射矩阵，或用 `feature.transform(fn)` 逐点变换三元向量，两者均更新自身并保留属性 |
| `obj.custom_properties()` | 同名方法读取扩展属性副本，传字典整体替换。Geometry、Feature 和 FeatureCollection 各自保存，独立于要素的 `properties()` |
| `gb.GeobufIndex.indexing(src, dst)`、`mmap_init(idx, src)` | 文件路径顺序一致。还可直接用 `ns.GeobufIndex.indexing(data)` 生成 bytes，再用 `init(idx, data)` 完成纯内存读取 |
| 自定义 `feature_id`、`packed_rtree` 选项，`decode_header`、`decode_non_features`、投影工具等 | 未逐项提供同名接口。索引优先取要素 ID，缺少时按属性 id、feature_id、fid 查找。需要自定义键时先显式设置 `f.id(value)` |

下面演示两次跨库传输。只有这个示例需要额外安装 `pybind11-geobuf`。

```python
import json
import pybind11_geobuf as gb
import notshapely as ns

old = gb.geojson.GeoJSON().from_rapidjson(
    gb.rapidjson({"type": "Point", "coordinates": [1.25, 2.5, 3]})
)
point = ns.Point().from_geobuf(old.to_geobuf(precision=7))
assert point.z == 3
wire = point.to_geobuf(precision=7)
assert json.loads(gb.Decoder().decode(wire)) == point.to_dict()
```

迁移时分别抽查几何、Feature 和 FeatureCollection。保留一份原始坐标，重点核对负数舍入、二维坐标补零、数字或字符串 ID、嵌套属性以及索引命中序号。旧索引只配合生成它的原始数据使用。

## 8. 按任务查找 API

以下名称从 `notshapely` 顶层调用。对象属性与函数写法不同，例如 `g.area` 对应 `ns.area(g)`。二元集合运算也可用 `&`、`|`、`-`、`^`。

| 任务 | 入口 |
| --- | --- |
| 创建几何 | Point、LineString、LinearRing、Polygon、MultiPoint、MultiLineString、MultiPolygon、GeometryCollection、box |
| 几何格式 | from_wkt、to_wkt、from_wkb、to_wkb、from_geojson、to_geojson、from_polyline、to_polyline |
| 批量构造 | points、linestrings、linearrings、polygons、multipoints、multilinestrings、multipolygons、geometrycollections、empty |
| 类型和维度 | GeometryType、geom_type、get_type_id、get_dimensions、get_coordinate_dimension、is_geometry、is_valid_input、has_z、has_m、get_x、get_y、get_z、get_m |
| 遍历组成部分 | get_geometry、get_num_geometries、get_parts、extract_unique_points、get_point、get_num_points、get_segments、get_rings、get_exterior_ring、get_interior_ring、get_num_interior_rings、get_num_coordinates、count_coordinates |
| 度量和位置 | area、length、bounds、total_bounds、distance、centroid、point_on_surface、shortest_line、hausdorff_distance、frechet_distance |
| 空间关系 | contains、contains_properly、within、covers、covered_by、intersects、disjoint、touches、crosses、overlaps、dwithin、relate、relate_pattern、equals、equals_exact、equals_identical |
| 有效性与修复 | is_valid、is_valid_reason、make_valid、is_simple、is_ring、is_closed、is_ccw、remove_repeated_points |
| 集合运算与归约 | intersection、union、difference、symmetric_difference、intersection_all、union_all、unary_union、symmetric_difference_all、disjoint_subset_union、disjoint_subset_union_all |
| 轮廓与构造 | boundary、envelope、convex_hull、concave_hull、buffer、BufferCapStyle、BufferJoinStyle、clip_by_rect、simplify、snap、segmentize |
| 包围、宽度和间距 | oriented_envelope、minimum_rotated_rectangle、minimum_bounding_circle、minimum_bounding_radius、maximum_inscribed_circle、minimum_width、minimum_clearance、minimum_clearance_line |
| 方向、精度与坐标 | reverse、normalize、orient_polygons、force_2d、force_3d、transform、transform_coordseq、get_precision、set_precision、get_srid、set_srid |
| 线性参考与线网 | line_interpolate_point、line_locate_point、line_merge、offset_curve、shared_paths、node、split、polygonize、polygonize_full、build_area |
| 剖分与覆盖 | delaunay_triangles、constrained_delaunay_triangles、voronoi_polygons、coverage_is_valid、coverage_invalid_edges、coverage_clean、coverage_simplify、coverage_union、coverage_union_all |
| 批处理控制 | setup_signal_checks 调整批量循环检查 Python 信号的间隔 |

## 9. 上线前检查

1. **维度与格式**。支持 XY 和 XYZ，运算后的 Z 保留规则可能与 GEOS 不同。没有 M 或 XYZM 存储。检查非有限坐标和 Multi 几何内部的 EMPTY 成员。历史 pickle 建议先在原环境转成 WKB 或 GeoJSON。
2. **数值与拓扑**。用真实样本测试近共线、近共圆、嵌套环、极窄缝隙和无效几何。修复、覆盖清理、简化与剖分可能给出不同结果，约束边无法恢复时可能抛错。
3. **数组与错误处理**。确认输出类型、形状、空值、参数默认值和异常处理。部分格式输出、插值及构造入口只接受标量。安装包附带类型存根，编辑器可查看具体签名。
4. **规模与性能**。线网打断、Voronoi、覆盖检查和最小间距可能需要成对比较。先用代表性数据计时，再考虑空间索引、批量点查询和分批处理。
