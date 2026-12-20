# 与 Shapely 2.2.0 的兼容范围

开发时用相邻仓库 `../shapely/` 查看接口与样例，Python 差分测试固定使用发行版 2.2.0。运行时依赖为 NumPy，几何实现使用 C++17、Mapbox 和 Boost.Geometry。用户无需安装 Shapely 或 GEOS。

## 验收方法

- `make test` 构建扩展并运行 pytest。安装 pybind11-geobuf 后还会运行跨库索引测试。
- `tests/test_coverage.py::test_api_inventory` 检查 Shapely 顶层由 inspect.isfunction 识别、名称不以下划线开头的 143 个函数是否均有同名可调用入口。这项检查只统计名称，未验证所有参数、返回类型或行为。
- `make benchmark` 对照 Shapely 的标量运算、数组、STRtree、WKB 与线性参考。输出为本机 7 轮中位数，单位为微秒。面积冷热对照排除构造时间。
- `make benchmark_gometry` 安装可选的 gometry 和 polyline-rs，验证[平面接口](gometry-comparison.md)和 Polyline 互读。线性参考分开测量首次、第二次和重复投影。最新[平面性能对比](planar-performance.md)还覆盖聚簇点、带孔窗口、距离阈值广播和不同字节序的 WKB。历史数据见[平面优化复测](gometry-optimization.md)和 [0.3.0 最终对比](gometry-0.3.0.md)。
- `make benchmark_fast_crossing` 对照 fast-crossing 0.2.1、Shapely 和 gometry，分开测量[线段与整线的外包框、精确相交、裁剪、里程和投影](line-performance.md)。NumPy 数值数组可直接构造折线和环。长线查询复用分段外包框，等距投影取原线最早的里程。
- `make benchmark_transforms` 安装可选的 fast-crossing、pybind11-coordtransform 和 mpmath，分别验证[局部坐标和 GCJ-02 转换](coordinate-transforms.md)的精度和速度。
- 不要求顶点起点、环方向、分块顺序、等距候选顺序一致。按接口分别使用拓扑相等、数值误差、类型、索引和字节级断言。

## 上游用例迁移

`reference/shapely/tests` 保存相邻仓库 2.3 开发版的完整测试快照。直接执行其中的原始文件会调用 Shapely 自身，且 2.2.0 缺少部分开发版异常类型。默认 pytest 入口为 tests/。使用 `make test`，或在已构建环境中执行 `.venv/bin/python -m pytest tests/test_wkt_parity.py tests/test_upstream_predicates.py`。

- WKT 差分测试从上游 Python 源码的字符串常量提取有效 XY、XYZ 输入，双方各自调用 from_wkt，逐项检查元数据、度量、谓词、集合操作和几何结果。空点取坐标会报错，本库用 ValueError，Shapely 用 GEOSException。
- 上游谓词测试复用 test_predicates.py 的参数表和数组断言，额外比较数组的每个值。集合操作测试检查形状、几何类型和拓扑相等。
- 原始快照不计入通过数。尚未逐项适配所有上游用例，包括 M/ZM、非有限坐标、Multi 几何内的 EMPTY 成员、GEOS 私有异常、绘图和历史 pickle。测试覆盖范围不能视为完全兼容声明。

## 选用接口

| 用途 | 常用入口 | Python 测试 |
| --- | --- | --- |
| 构造、类型、坐标及环 | points、box、get_point、get_geometry、force_3d、orient_polygons | test_accessors、test_collections |
| 广播与归约 | distance、contains、union_all、intersection_all、total_bounds | test_accessors、test_operations、test_collections |
| 格式与变换 | from_wkt、to_wkb、from_geojson、to_ragged_array、transform、transform_coordseq | test_interchange、test_ragged |
| Google Polyline 扩展 | from_polyline、to_polyline、geometry.to_polyline | test_polyline、test_gometry |
| extras 与 GeoJSON 坐标转换 | lla2enu_cheap、enu2lla_cheap、wgs84_to_gcj02、gcj02_to_wgs84 | test_coordinate_transforms、test_coordinate_transform_compat |
| 谓词与测量 | relate、crosses、touches、minimum_clearance、shortest_line | test_analysis、test_metrics |
| 构造运算 | buffer、segmentize、simplify、minimum_rotated_rectangle、maximum_inscribed_circle | test_analysis、test_metrics、test_editing |
| 线网与剖分 | node、polygonize_full、split、make_valid、delaunay_triangles、voronoi_polygons | test_linework、test_triangles |
| 面覆盖与偏移 | coverage_is_valid、coverage_clean、coverage_simplify、offset_curve | test_coverage |
| 空间索引 | STRtree.query、nearest、query_nearest | test_tree |

## 已知差异

- Geometry 和 Feature 可变，getter 返回快照。集合运算取出 Feature 的几何，结果不继承属性。STRtree 保存构造时的几何快照和输入序号，修改原对象后需要重建索引。prepare 预热现有 Boost 缓存，未实现 GEOS 的 prepared geometry 索引。
- 平面运算使用 XY。Mapbox 支持 XY 和 XYZ，不存 M 或 XYZM。has_m 对现有几何为 False，get_m 返回 NaN。跨维度构造及运算后的 Z 保留规则与 GEOS 不完全一致。as_numpy() 固定只读 N×3，get_coordinates() 默认返回 N×2。
- 提供顶层入口及 geometry、strtree 的常用导入方式。尚未覆盖所有子模块、旧版别名、错误类型、精确签名和 GEOS 专有选项。setup_signal_checks 控制本库批量循环的 Python 信号检查间隔。
- 支持部分 NumPy 广播。并非 NumPy ufunc，未统一实现 out、where、indices、axis、grid_size 等可选参数。部分距离、插值、格式输出和构造函数仅接受标量。WKT、WKB 支持 XY/XYZ，解析错误策略为 raise 和 ignore。
- 复杂拓扑、浮点容差、无效几何修复、覆盖清理和简化采用独立算法。近共线、近共圆、嵌套环或极窄缝隙可能导致结果差异。约束剖分无法恢复约束边时会报错。未验证全部 GEOS 退化情形，不能据入口数量推断完全等价。
- 线网打断、Voronoi、覆盖检查和最小间距存在成对遍历，超大输入应先用实际数据评估耗时。空间检索可先用 STRtree 筛选候选几何。
