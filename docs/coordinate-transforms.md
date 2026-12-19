# 局部 ENU 与 GCJ-02 转换复测

四个函数都放在 `notshapely.extras`。传入数组或 GeoJSON 对象时，函数返回新结果。Geometry、Feature、FeatureCollection 的同名方法会更新自身并返回 `self`。用法和坐标约定见[教程](../src/notshapely/tutorial.md#局部坐标和-gcj-02)。

## 正向转换的精度

检查 [pybind11_coordtransform 0.1.3 的实现](https://github.com/9ightybuilder/pybind11_coordtransform/blob/070051f7027a2c120082417f453f5dbddb328c3a/src/main.cpp) 时发现，批量转换默认用首行决定整批是否转换。例如先放 `(0, 0)` 再放北京的 `(116.397128, 39.916527)`，两行都会原样返回。调换顺序后两行都会转换。notshapely 始终逐点应用公式，没有境内判断。对标时显式关闭参考库的地域判断。

用 mpmath 在 80 位十进制精度下直接计算原公式，输入与两个库使用相同的双精度数，最后把结果舍入为 float64。样本包括 4096 个随机点和 12 个固定点，其中一个输入 `(116.481499, 39.990475)` 取自[高德坐标转换文档](https://lbs.amap.com/api/webservice/guide/api/convert)。未调用线上服务。

| WGS84 → GCJ-02 | 全部 4108 点最大分量误差 | 采样矩形内最大误差 |
|---|---:|---:|
| pybind11-coordtransform 0.1.3 | 8.88 × 10⁻¹⁶° | 1 ULP |
| notshapely 0.3.0 | 1.42 × 10⁻¹⁴° | 1 ULP |

在采样矩形内，两个正向实现与高精度结果都最多相差一个浮点间隔。notshapely 复用三角函数的倍角与和角关系，减少重复求值。下面的米级往返误差主要来自逆向算法。

## 逆向转换的误差

用 NumPy `default_rng(20261219)` 在经度 73.66° 到 135.05°、纬度 3.86° 到 53.55° 的矩形内均匀采样 10 万个 WGS84 点。该范围只用于选取样本。将参考库正向生成的同一批 GCJ-02 坐标分别交给两个库反解。在各原始纬度处用 WGS84 的东西、南北米制比例换算经纬度残差，取二维长度。

| GCJ-02 → WGS84 | 中位数（米） | P95（米） | 最大值（米） | 最大分量误差 |
|---|---:|---:|---:|---:|
| pybind11-coordtransform 0.1.3 | 0.640 | 2.202 | 4.789 | 5.36 × 10⁻⁵° |
| notshapely 0.3.0 | 1.96 × 10⁻¹⁰ | 2.46 × 10⁻⁹ | 4.80 × 10⁻⁹ | 5.68 × 10⁻¹⁴° |

参考库在目标点处减去一次偏移。notshapely 用解析雅可比矩阵做二维牛顿迭代，代回正向公式检查残差。经度 105° 附近的平方根项会使导数不稳定，迭代失败时用经度二分并重新求解纬度。无法收敛会抛出 `ValueError`。

**这些数字只衡量公式的数值一致性，无法推断地图或实测定位精度。** 模型在两极无定义，极高纬度可能存在多个解。例如用 `default_rng(1001)` 在经度 ±180°、纬度 ±89.9° 间再抽 1 万个点，两个点反解到了不同的经度，最大差约 0.166°，代回正向计算的最大残差仍小于 10⁻¹²°。

## 耗时

Apple M3、CPython 3.12.10、NumPy 2.5.5。每项在三个进程中各测七轮，先取进程内中位数再取三个进程的中位数。表中为处理 10 万点的单次调用时间，包含分配输出。局部坐标使用 XYZ，GCJ-02 使用 XY。完整的 16、1024、100000 点计时见 [CSV](coordinate-transforms.csv)，文件中单位为微秒。

| 操作 | notshapely（毫秒） | 参考库（毫秒） | 参考库接口 |
|---|---:|---:|---|
| `lla2enu_cheap` | 0.145 | 0.197 | fast-crossing 0.2.0 的 `tf.lla2enu` |
| `enu2lla_cheap` | 0.140 | 0.196 | fast-crossing 0.2.0 的 `tf.enu2lla` |
| `wgs84_to_gcj02` | 3.210 | 7.225 | pybind11-coordtransform 的 `wgs84_to_gcj02_Nx2` |
| `gcj02_to_wgs84` | 16.006 | 7.228 | pybind11-coordtransform 的 `gcj02_to_wgs84_Nx2` |
| FeatureCollection 的 LLA → ENU → LLA | 0.932 | — | 单个 LineString，计两次原地调用 |

10 万点时 GCJ-02 正向吞吐约为参考库的 2.25 倍。逆向为提高精度多次计算偏移，耗时约为参考库的 2.21 倍。小数组的调用开销占比更大，例如 16 点的 LLA → ENU 分别为 1.11 和 0.85 微秒。

局部 ENU 用锚点纬度的固定比例，参考库设置 `cheap_ruler=True`。两边共用锚点 `(121.5, 31.2, 45.25)`，东、北、上三个分量的采样标准差分别为 1000、1000、100 米。另在六个纬度检查默认锚点、手动锚点和跨库往返。局部近似适合小范围，在大范围上比例会随纬度变化。

运行 `make benchmark_transforms` 安装可选对照包并执行[跨库测试](../tests/test_coordinate_transform_compat.py)与[精度和计时脚本](../benchmarks/coordinate_transforms.py)。这些对照包不会随 notshapely 安装。
