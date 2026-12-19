# 平面几何对标与优化建议

本文记录首次对标的基线，保留当时的实现说明和原始数据。后续结果见[平面几何优化复测](gometry-optimization.md)和 [0.3.0 最终对比](gometry-0.3.0.md)。

在 Apple M3、macOS arm64、Python 3.12.10、NumPy 2.5.5 上比较 notshapely 0.2.0（6f564ea）、gometry 4.0.0、Shapely 2.2.0 和 polyline-rs 3.0.2。后两种 Rust 包使用发行 wheel，源码参考 ../pkgs 的 bcc3291a8，版本一致，未证明 wheel 与这一提交逐字节对应。只比较无 CRS 的平面 XY。Polyline 独立测试。

运行 `make benchmark_gometry` 安装可选依赖并验证。单独运行 `RAYON_NUM_THREADS=1 .venv/bin/python benchmarks/compare_gometry.py > results.csv` 导出[完整数据](gometry-results.csv)。固定种子 42，限制 Rayon 为一个线程，未限制其他线程池。每项七轮，表中为每次调用的中位微秒，CSV 另存极值、每轮次数和吞吐量。短调用包含 Python 调度开销。first 在每轮计时前从 WKB 新建对象，只测第一次计算。其余复用对象，含返回值释放。建树也含析构。未显式 prepare Shapely，不能推断手动预处理后的性能。

## 接口对照

| 用途 | notshapely / Shapely | gometry | 验证边界 |
|---|---|---|---|
| 点、线、面、Multi、集合 | from_wkt / from_wkb | 同名，默认无 CRS 平面 | 分别读相同 WKT，比较空值、有效性、面积、长度、非空范围 |
| 基础量 | area、length、bounds、centroid 属性 | 前三项为属性，centroid() | 空范围可能为 None，避免直接和 NaN 元组比较 |
| 拓扑与距离 | 模块函数 | 同名模块函数 | contains、within、covers、intersects、touches、crosses、overlaps、disjoint、distance，含孔洞与边界 |
| 线性参考 | line_interpolate_point、line_locate_point | line_interpolate、line_locate 方法 | 单线，按距离或 normalized，重复点另测属性 |
| 构造 | convex_hull、envelope、simplify、buffer | 同名方法 | simplify 默认 VW，需要指定 dp。buffer 以 tolerance 控制精度，和 quad_segs 不等价，只验单位圆面积 |
| 叠加 | intersection、union、difference、symmetric_difference、union_all | 同名函数 | 用 Shapely 拓扑相等验证，计时仅前四项的相交矩形 |
| 批量 | points 返回 NumPy 对象数组 | points 返回 GeometryArray | 同一 N×2 数组，距离为数组对单点广播，另测 Python 循环 |
| 索引 | STRtree.query 默认包围盒，predicate 可选 | SpatialIndex.candidates 查包围盒，query 默认精确相交 | nearest 单点返回标量与数组有别，比较唯一最近下标 |
| I/O | from_*、to_* | from_*、对象.to_* | GeoJSON 读入显式 crs=None。按默认输出格式测，WKT 精度和文本长度可能不同，只校验面积往返 |

## 实测中位耗时（µs）

| 操作 | 规模 | notshapely | gometry | Shapely | 本库耗时 / gometry |
|---|---:|---:|---:|---:|---:|
| intersection | 4 | 4.1561 | 4.2788 | 6.8444 | 0.971× |
| union | 4 | 3.7017 | 4.0919 | 7.1676 | 0.905× |
| difference | 4 | 3.1031 | 4.2101 | 6.9528 | 0.737× |
| symmetric_difference | 4 | 22.9108 | 4.3133 | 7.2094 | 5.31× |
| bent.locate | 65536 | 356.8961 | 0.9623 | 720.7291 | 371× |
| bent.interpolate | 65536 | 82.3351 | 0.2776 | 487.0105 | 297× |
| area | 65536 | 0.0395 | 43.4963 | 49.672 | 0.000908× |
| length | 65536 | 0.0408 | 58.0 | 39.6261 | 0.000703× |
| bounds | 65536 | 0.0623 | 0.0555 | 0.8001 | 1.12× |
| area.first | 65536 | 238.4996 | 43.0001 | 50.2919 | 5.55× |
| contains.inside | 65536 | 0.0715 | 0.1727 | 76.05 | 0.414× |
| contains.edge | 65536 | 0.0474 | 0.2207 | 0.9002 | 0.215× |
| contains.outside | 65536 | 0.0428 | 0.1204 | 0.6701 | 0.355× |
| contains.corner | 65536 | 0.1148 | 0.1413 | 64.5764 | 0.812× |
| from_wkb | 65536 | 654.1456 | 24.8609 | 449.2082 | 26.3× |
| to_wkb | 65536 | 681.4166 | 38.2439 | 1100.2081 | 17.8× |
| to_wkt | 65536 | 26380.5003 | 4591.417 | 5870.0 | 5.75× |
| from_wkt | 65536 | 20177.6251 | 1907.7081 | 5708.958 | 10.6× |
| to_geojson | 65536 | 19013.2922 | 4530.2091 | 13277.4999 | 4.2× |
| from_geojson | 65536 | 14192.0834 | 12846.4997 | 24184.667 | 1.1× |
| locate.first | 65536 | 308.333 | 10058.458 | 712.5414 | 0.0307× |
| locate | 65536 | 224.8959 | 7752.0004 | 729.6461 | 0.029× |
| interpolate.first | 65536 | 189.8748 | 167.375 | 415.1249 | 1.13× |
| interpolate | 65536 | 70.8676 | 0.2502 | 416.0937 | 283× |
| points | 100000 | 80730.5416 | 17413.8332 | 11456.0002 | 4.64× |
| distance | 100000 | 2216.4998 | 925.7291 | 2056.3747 | 2.39× |
| points+distance | 100000 | 89506.4999 | 19057.6669 | 12446.8752 | 4.7× |
| build | 100000 | 52371.3748 | 8779.7916 | 12805.9997 | 5.96× |
| nearest | 100000 | 1.3732 | 1.0991 | 3.0831 | 1.25× |
| bbox.0.01 | 100000 | 1.7287 | 0.2528 | 1.5986 | 6.84× |
| query.0.01 | 100000 | 2.0831 | 0.3019 | 2.2368 | 6.9× |
| bbox.0.9 | 100000 | 6639.4173 | 195.887 | 533.75 | 33.9× |
| query.0.9 | 100000 | 14678.1248 | 192.6417 | 23078.2079 | 76.2× |

比值小于 1 表示本库耗时更少。规模为顶点数（不含闭合点）或点数。正多边形固定查询中心、首顶点、框外和框内面外。edge 是顶点，不能代表任意边。索引在单位方形内均匀采样，窗口边长 0.01 和 0.9，预计命中 0.01% 和 81%。点与矩形的包围盒命中即精确命中，不能外推到复杂面。毫秒级项目每轮可能仅一次，机器负载影响明显，参阅 CSV 波动范围，避免解读接近 1 的微小差异。

### 内存

独立进程生成同一批 10 万个点，保留点数组和索引。下表为 macOS 进程峰值 RSS（MiB），包含解释器和依赖，属于高水位，不能直接当作对象大小。复测命令为 `RAYON_NUM_THREADS=1 .venv/bin/python benchmarks/geometry_memory.py notshapely`，替换末尾库名即可，原始单位在 macOS 为字节。

| 库 | 输入就绪 | 构造点后 | 建树后 |
|---|---:|---:|---:|
| notshapely | 35.3 | 78.6 | 135.8 |
| gometry | 43.1 | 51.1 | 51.7 |
| Shapely | 36.3 | 56.5 | 68.3 |

## 如何取舍

1. **先减少批量对象和索引结果转换。** 在十万点上，单做 distance 仅约 2.2 ms，构造再计算却要 89.5 ms。gometry 用 GeometryArray，本库要生成逐点 Python 对象。优先保留现有返回契约，给连续 XY 输入增加直接计算路径。另在 bindings/tree.hpp 的 indices 中，vector 经过 nb::cast 再 np.asarray，批量还要 stack。先尝试一次分配 intp 输出并直接填充，用同一树和不同命中数拆测遍历与返回成本。风险在生命周期和返回顺序。建树应另查 InputArray 和节点复制，不能把全部差距归因于 Python。
2. **按需缓存线段累计长度。** analysis.hpp 每次插值扫描至目标段，gometry 的 geometry/line_index.rs 缓存段长和累计偏移。65536 点直线首次插值两者接近，重复插值相差约 283 倍。建议只对重复访问的长线启用前缀表和二分，双精度前缀每条约 512 KiB。保留短线扫描，验证负距离、重复点、归一化、端点和 setter 后失效。首次与重复调用差值包含其他开销，不能直接换算缓存成本。
3. **投影不要统一替换。** 同样规模，直线本库快约 34 倍，正弦线 gometry 快约 371 倍。其 line_index/locate.rs 可用 BVH 筛选候选，本库逐段投影。两组探针位置也不同，尚不能断言差异完全由曲率造成。保留线性路径，先对固定曲率、多种查询位置和并列最近段做矩阵实验，再决定索引触发条件。
4. **优化首次计算和 I/O。** operations.hpp 在首次 area 时构建 planar_cache，随后直接复用面积和长度。按本次测量，同一个大面约第六次面积查询开始抵消相对 gometry 的首次成本。考虑从 Mapbox XY 直接累计，避免仅求面积就生成完整 Boost 几何，需验证孔洞方向和数值精度。大面 WKB 解析约慢 26 倍，先分离读字节、容器分配和构造成本，再评估预分配与连续读写。不要将 WKT 默认格式差异归为纯算法性能。
5. **保留现有热缓存和点面判断。** 固定点重复 contains 四种位置均表现良好。矩形交、并、差也有竞争力。对称差单独落后，先补复杂面、孔洞和碎片数量变化的测试，再决定是否调整。以上没有修改核心算法或增加运行时依赖。

## Polyline 设计草案（首次对标时）

0.3.0 已实现 [Polyline 编解码](../src/notshapely/tutorial.md#google-polyline)，支持独立设置 XY 和 Z 精度。为兼容 gometry，实际接口也接收 Point，并将单个坐标解码成 Point。下文保留首次对标时的设计记录。

建议首版提供 `to_polyline(line, *, precision=5, z_precision=None) -> str` 和 `from_polyline(data, *, precision=5, z_precision=None) -> LineString`。沿用 Geometry / Feature 解包，只接受单条线。默认只编码 XY，串内顺序 Y、X。显式指定 z_precision 时要求输入确有 Z，顺序 Y、X、Z，解码方必须给出相同参数。三维是私有扩展，串本身没有维度标记，不能可靠检测用错参数。Z 保留原单位，不做 CRS 或高程转换。

- 参考 gometry 的 py/functions/polyline.rs，两个精度独立取整数 0 到 11。采用缩放后最近整数，正好一半向正无穷舍入。precision=0 时 (-0.5,0) 到 (1,2) 实测 gometry 输出 `??CA`，polyline-rs 的 encode.rs 采用远离零舍入，输出 `?@CC`。经典 Google 三点样例在两个库一致。
- 用 C++17 直接读写 Mapbox 坐标，检查非有限值、int64 缩放和差分溢出，用无符号位操作做 ZigZag 和每组 5 位编码。空线对应空串，拒绝单点、非法字符、超长或截断分组、残缺坐标。错误精度和数据抛 ValueError。
- 65536 点直线编码分别为 gometry 518 µs、polyline-rs 723 µs，解码 381 和 2699 µs。前者使用原生线对象，后者使用 Python 序列，差距含结果分配。两个库的二维结果已验证，首版实现时另补负高程、大正负跳变、独立精度及每轴半个量化单位的往返误差测试。首次对标时本库尚未实现编解码接口。
