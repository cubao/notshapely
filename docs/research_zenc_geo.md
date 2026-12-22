# zenc-geo、rattle-geo 与 notshapely 性能对比报告

报告日期：2026-12-22。

## 执行摘要

同一台 M4 Pro、同一批 zenc-geo WKB 数据的直接结果是：notshapely 的 `area` 快约 3.1–4.1 倍，warm point-in-polygon 只相差约 1.1–1.2 倍。zenc-native 的 WKB load 快约 3.4–3.8 倍，主要因为它只解析单环 Polygon 并立即释放扁平数组。intersection 和 buffer 的 zenc-native 数字分别快约 8–9 倍和 6 倍，但基准只保留面积 checksum，不返回完整几何，不能作为同语义 API 目标。

这次还修正了一个编译条件差异。nanobind 默认给绑定目标追加 `-Os`，它位于 `-O3` 之后，当前构建实际以大小优化为主。加入 `NOMINSIZE` 后绑定层使用 `-O3`，10 万对象的 WKB load 和 point-in-polygon 在最终源码的受控重跑中改善约 10% 和 8%，其他绑定密集型操作大多改善约 5%–20%。centroid 的单次计时受系统调度影响较大，报告保留原始测量，不把它外推成固定比例。`Polygon[] × Point[]` 的缓存快路径仍然保留。

rattle-geo 的优势集中在 predicates 和批量关系判断。本机没有 Rattle/AVX2 环境，暂时把它作为算法设计参考。

## 来源与版本

- [Is Zen C Faster Than GEOS? Geometry in a Language That Compiles to C](https://thunderheadxpler.blogspot.com/2026/12/is-zen-c-faster-than-geos-geometry-in.html)，博客发表于 2026-12-21。文章明确说明这是沿用 hare-geo 的合成数据实验，不是生产库。
- [Hare Meets GEOS: A Geometry Experiment Against Rust](https://thunderheadxpler.blogspot.com/2026/11/hare-meets-geos-geometry-experiment.html)，博客发表于 2026-11-30。
- [mraad/zenc-geo](https://github.com/mraad/zenc-geo)，本地抓取的最新提交为 `3e6404dea0bb4d3015e69ca97177cf4a197a690e`（2026-12-21 16:49:51 -0500）。
- [mraad/rattle-geo](https://github.com/mraad/rattle-geo)，本地抓取的最新提交为 `cb4d53cc8edadef69e504de30dee0493c645aae`（2026-12-21 07:43:03 -0500）。这是 Rattle 语言实现 OGC predicates、validity 和 repair 的实验项目。
- 主要一手材料是仓库的 [`README.md`](https://github.com/mraad/zenc-geo/blob/main/README.md)、[`docs/benchmarks.md`](https://github.com/mraad/zenc-geo/blob/main/docs/benchmarks.md)、[`native.zc`](https://github.com/mraad/zenc-geo/blob/main/native.zc)、[`overlay.zc`](https://github.com/mraad/zenc-geo/blob/main/overlay.zc)、[`buffer.zc`](https://github.com/mraad/zenc-geo/blob/main/buffer.zc)、[`geos.zc`](https://github.com/mraad/zenc-geo/blob/main/geos.zc) 和 CSV 原始结果文件。
- rattle-geo 的一手材料是 [`README.md`](https://github.com/mraad/rattle-geo/blob/main/README.md)、[`docs/OVERVIEW.md`](https://github.com/mraad/rattle-geo/blob/main/docs/OVERVIEW.md)、[`results/final.md`](https://github.com/mraad/rattle-geo/blob/main/results/final.md)、[`results/phase12.md`](https://github.com/mraad/rattle-geo/blob/main/results/phase12.md)、[`relate/src/engine.rt`](https://github.com/mraad/rattle-geo/blob/main/relate/src/engine.rt)、[`locate/src/locator.rt`](https://github.com/mraad/rattle-geo/blob/main/locate/src/locator.rt) 和 [`batch/src/lib.rt`](https://github.com/mraad/rattle-geo/blob/main/batch/src/lib.rt)。

## 基准设计

两篇文章使用固定种子生成的星形多边形，每个多边形 64 个顶点，总共 1,000,000 个测试点。每个程序做 2 次热身、10 次计时，重复 3 轮并取轮次中位数。所有程序单线程，并以 `rust-geos` 校验 checksum。hare-geo 只在一个 Arch Linux/OrbStack 虚拟机上比较，zenc-geo 后续扩展到 Apple M4 Pro、Xeon 8559C、2014 Xeon E5、Jetson Orin、DGX Spark 五类机器。

比较对象为 `rust-geo`（geo 0.33 纯 Rust）、`rust-geos`（geos 11.3 → GEOS 3.15.1）、`zenc-geos`（Zen C 直接调用 GEOS C API）和 `zenc-native`（Zen C 原生实现）。zenc-geo 文档说 Zen C 构建使用 `zc build --release`，输出 C 再交给 gcc/clang，默认 `-O3`，无 LTO、无 `-march=native`。

### checksum 基准到底测了什么

zenc-geo 的 `bench.zc` 每次调用都返回一个 `f64`。`area`、`centroid`、`hull`、`intersection` 和 `buffer` 把每个结果的面积或坐标累加，`pip` 累加命中数量，`load` 返回记录数。这个值用于防止编译器删掉计算，也用于检查 `zenc-native` 和 `zenc-geos` 的结果是否一致。

这个接口不会把结果几何交给调用者。`zenc-geos` 的交集和缓冲会创建 GEOS 结果，读取面积后马上 `destroy`。`zenc-native` 的交集只把面积和关系写入 scratch 返回值，缓冲只返回面积和 ring 数量，完整的输出坐标没有形成可供调用者使用的 Geometry。WKB load 也是解析后立即释放。

所以 checksum 不是伪造的时间，它确实包含了算法计算和临时结果构造的成本。它省掉了完整 geometry 的所有权转移、结果数组写出、Python 对象创建以及后续调用者可见的拓扑结构。notshapely 的 `intersection` 和 `buffer` 返回完整的 NumPy object array 与 Mapbox geometry，这部分工作必须单列出来。公平比较需要把 checksum kernel 和完整 API 分成两层，不能把两者直接排成一张胜负表。

### 公平比较矩阵

| 维度 | zenc-geo benchmark | notshapely benchmark | 结论 |
|---|---|---|---|
| 输入 | mmap 后的记录指针，native 只接受单环 Polygon | 同一 WKB 记录，解析成完整 Geometry 对象 | 字节来源相同，支持范围不同 |
| 计算 | native 是扁平 XY 专用 kernel，GEOS 路径直接调用 C API | C++17 通用 Node、Boost.Geometry 和 PolygonQuery | 可以比较 kernel 方向，不能外推完整 API |
| 输出 | checksum、计数或临时结果面积 | NumPy 数组和可继续使用的 Geometry | intersection/buffer 的输出成本不等价 |
| 校验 | `zenc-geos` 与 `zenc-native` checksum 相等 | pytest 与 Shapely/GEOS differential tests | 两边都做正确性校验，覆盖集合不同 |
| 编译 | zenc release `-O3` | 本轮 `_core` release `-O3` | 编译优化条件已对齐到主要级别 |

### 是否属于 hack

从源码看，zenc-geo 不是把计时器做成假的。GEOS 路径确实调用 `GEOSWKBReader_read`、`GEOSIntersection` 和 `GEOSBuffer`，native 路径也有独立的 WKB、overlay 和 offset 实现，结果 checksum 会和 GEOS 对照。它做的是有意的 workload specialization。输入限制为简单单环 polygon，输出缩成面积或数量，难处理的退化情况返回错误，benchmark 不承担完整 geometry API 的职责。

因此它的成绩适合回答“专用面积 kernel 能多快”，不适合回答“完整对象库能多快”。真正需要借鉴的是 flat XY 布局、未对齐读取的 `memcpy`、envelope 早退、候选边过滤和每线程 scratch。把边界语义、洞、多部件、鲁棒 predicate 或结果对象删掉，会得到不符合 notshapely API 的数字。

## 可核对的结果

### 绑定成本

zenc-geo 的五机汇总显示，GEOS 从 Zen C 调用和从 Rust 调用几乎相同。Linux 上 7 个操作中 5 个为 `0.97x–1.01x`，例外主要是最短的 `area` 和小 N 的 `load`。博客的表述是“4/7 个操作在所有机器上为 `0.99x–1.01x`”。仓库实现仅在 [`geos.zc`](https://github.com/mraad/zenc-geo/blob/main/geos.zc) 增加检查包装器和线程局部错误消息，头文件通过 `include <geos_c.h>` 直接使用。

### 原生简单操作

在 Xeon 8559C、N=100,000 的仓库表中，单次耗时如下（ms）：

| 操作 | rust-geo | rust-geos | zenc-geos | zenc-native |
|---|---:|---:|---:|---:|
| WKB load | 36.3 | 180 | 183 | 43.0 |
| area | 6.95 | 8.63 | 9.44 | 6.57 |
| centroid | 19.0 | 102 | 102 | 10.2 |
| convex hull | 283 | 792 | 789 | 272 |
| point in polygon | 136 | 418 | 418 | 151 |
| intersection | 4668 | 11881 | 11853 | 689 |
| buffer 0.1 | 21627 | 20713 | 20714 | 3374 |

仓库的跨机器比值结论是原生 Zen C 对 GEOS 为 `0.06x–0.93x`，对 `rust-geo` 的简单操作约 `0.43x–1.17x`。交集是 `0.15x–0.17x` 的 Rust `geo` 时间、约 `0.06x` 的 GEOS 时间。原生实现只支持单环简单多边形，交集不做 robust predicates 或 snapping，不构造输出几何对象，遇到难以判定的边界情形返回错误。因此这些数字不能直接当作 GEOS 语义等价的速度承诺。

## 算法差异与可靠性

### WKB load

`zenc-native` 的 `parse_polygon` 只接受 little-endian、二维、单个外环的 Polygon。它把记录映射到内存，使用 `memcpy` 读取未对齐的 `f64`，复制到交错的 `x,y` 数组，解析完成后立刻释放。它不需要处理多几何、Z、SRID、嵌套 GeometryCollection、属性或 Python 对象。

notshapely 的 `WkbReader` 同样使用 `string_view` 和 `memcpy`，但要保留完整 Mapbox Node。它支持两种字节序、二维和三维坐标、SRID、所有 OGC 几何类型、嵌套集合和错误策略。批量 `from_wkb` 还要创建 NumPy object array，并为每项构造可由调用者继续使用的 geometry 对象。

因此 zenc-native 的 8.8 ms 对 notshapely 的约 30.4 ms，主要是输入子集和对象生命周期的差异。可以借鉴的是保持现有通用解析器，同时增加内部的连续坐标视图或专门的批量消费接口。不能把通用 `from_wkb` 改成只接受单环 WKB 来追逐这个数字。

### point in polygon

zenc-native 使用基本 crossing-number。源码明确写着边界点的结果可能任意，它没有洞、多环、多部件和 boundary-inclusive 模式。我们在本机编译了一个方形案例，底边 `(1,0)`、左边 `(0,1)` 和顶点 `(0,0)` 都被它判为 `contains=True`。notshapely 的 `contains` 对这三个点返回 `False`，`intersects` 返回 `True`，符合现有 API 的边界语义。

notshapely 的 `PolygonQuery` 先做 envelope 和矩形短路，再使用 Y-stripe 索引、鲁棒 orientation、洞过滤和显式 boundary 状态。对于随机的内部点，两种算法做的是相同的奇偶规则，所以 zenc-native 只比当前完整批量路径快约 1.1–1.2 倍。对边界、洞、非有限坐标和多部件输入，notshapely 的算法更完整，zenc-native 的结果不能作为等价实现。

这里还存在一个缓存公平性问题。当前表格的 Python benchmark 先做热身，`PolygonQuery` 会留在 Geometry cache 中，所以表格测的是 warm prepared workload。zenc-native 没有预处理，zenc-geos 则在每次 `g_pip()` 内创建并销毁 GEOS prepared polygon。单独测一次性 cold workload 时，notshapely 在 N=10,000 约 75.7 ms，在 N=100,000 约 200.5 ms，时间包含建立 Y-stripe 的成本。现在的批量快路径已经按同一 polygon 的连续点数选择策略。只有一个点时走不建 stripes 的鲁棒线性扫描，至少两个连续点时复用 stripes。一个点每 polygon 的 N=100,000 workload 下降到约 52.0 ms cold 和 21.3 ms warm。当前十个点每 polygon 的 workload 仍然选择 stripes，因为建立索引后总成本更低。

### intersection

zenc-native 的 `overlay.zc` 是针对两个无洞简单多边形的 Greiner–Hormann clipping。它加了 envelope 早退、按最小 x 排序的 sweep-and-prune 候选边、entry/exit 标记和每线程可复用 scratch。它只返回 relation、面积和 scratch ring，遇到退化接触或需要 robust predicate 的交叉会返回 `Err`。

notshapely 的 `intersection` 使用 Boost.Geometry 的通用 overlay，并为线与面、点接触、空结果、重复点和混合维度做了额外处理。它返回完整 Node，必要时合并 disconnected components，并保留 OGC 的输出维度。当前差距来自算法专门化、scratch 分配、通用类型分派和完整结果写出，不能只用 checksum 倍率判断。

### buffer

zenc-native 的 `buffer.zc` 复刻 GEOS 默认的 raw offset curve，圆角每四分之一圆 8 段，再用 winding-number 过滤自交曲线。它复用 scratch，最后只报告面积和 ring 数量。源码声明使用普通浮点，不处理所有接触情形，某些自触或歧义情况返回 `Err`。

notshapely 的 `buffer` 通过 Boost.Geometry 支持点、线、面、cap/join/mitre 参数和负距离，并返回完整 polygon 结果。它还要合并多个部件并转换到 Mapbox Node。zenc-native 在简单单环上很适合作为面积 kernel 参考，但不能直接替换通用 buffer。

### Join 和 predicates

zenc-geo 新增的索引 join 在文档中报告单线程 100,000 个多边形与 800,800 个方格耗时 0.86–2.4 秒，相对 GEOS join 约快 28–37 倍。48 线程、1,000,000 个多边形与 8,008,000 个 tile 报告 0.65 秒。该实现使用扁平数组、共享 scratch buffer 和线程分片。博客同时警告 APRIL 栅格过滤在该数据上反而慢 16–24%，因为 94% 候选对仍需精确测试。

`relate/` 是 JTS RelateNG 规则的原生移植。仓库文档称 98,000,000 个随机几何对以及 GEOS/JTS 测试文件均为 0 差异，十个 OGC 谓词通常为 GEOS 的 `0.4x–0.6x`，跨线程可扩展。这个结果同样依赖该项目的测试范围和输入模型。

## 对 notshapely 的直接启示

1. **先分清算法差异和语言/绑定差异。** zenc-geo 的 GEOS 绑定几乎无额外成本，原生快主要来自少建对象、扁平连续数组、复用 scratch、专门化输入和更弱的鲁棒性保证。
2. **不要把简单单环 kernel 的结果外推到完整 API。** zenc-geo 明确限制了 holes、multipolygons、异常边界和 robust predicates。notshapely 的 Mapbox 容器、Feature 属性、错误语义和通用几何类型会改变成本结构。
3. **最值得对照的热点是分配/对象生命周期、WKB 解析、point-in-polygon 预处理策略、批量 join 的数据布局与线程拆分。** zenc-geo 的 [`native.zc`](https://github.com/mraad/zenc-geo/blob/main/native.zc) 通过 `memcpy` 读取未对齐 f64，[`overlay.zc`](https://github.com/mraad/zenc-geo/blob/main/overlay.zc) 复用每线程 scratch，[`geos.zc`](https://github.com/mraad/zenc-geo/blob/main/geos.zc) 则直接复用 GEOS C API。
4. **公平比较必须统一数据、语义、编译器和校验。** zenc-geo 文档指出它与 hare-geo 的机器不同，不能直接比较两份表中的绝对时间。它还未使用 LTO 或 `-march=native`，而 Rust 侧使用 fat LTO，因此结果更多说明实现/算法差异，而不是 Zen C 本身的上限。
5. **可靠性是主要取舍。** 博客明确称 native intersection/buffer 不是生产实现，且输入受限。Zen C 无边界检查，项目开发中曾发现多个编译器 bug。notshapely 若借鉴其布局，应保持现有几何有效性、错误处理和缓存不变式，并单独验证退化、孔洞、多部件和 NaN/Inf 输入。

## rattle-geo 的补充观察

rattle-geo 不实现 buffer、intersection 或 union，它把这些工作留给 GEOS，专注于十个 OGC predicates、DE-9IM、validity、repair 和批量关系判断。仓库称随机对和固定对合计 1,864,772 个 parity cases 与 GEOS 3.15.1 无差异，`batch` 在 1、2、3、8、96 线程上给出相同字节结果。这个项目要求 x86-64 Linux 和 AVX2，不能直接在本机 M4 Pro 上复现。

其 Xeon 8559C 单核数据中，每个 polygon 有 1,000 个顶点时，`area/area intersects` 为 4.68 µs 对 GEOS 的 9.82 µs，`relate` 为 21.1 µs 对 29.5 µs，`area/point intersects` 为 0.21 µs 对 1.02 µs。对 48 组 prepared rows，只有 5 组 GEOS 更快，通常是小几何或大量线段互相穿越的场景。`results/phase12.md` 还显示，单个关系调用内部并行收益最多约 1.5x，因此项目选择把线程放到多 pair 的 `batch` 层。

它对 notshapely 的意义是：

- 先用 bounds、dimension 和空几何做便宜的短路，再进入 DE-9IM 主流程。notshapely 当前 `relate()` 对非空几何直接调用 `boost::geometry::relation`，这是关系谓词的首要检查点。
- 对同一个 geometry 的大量点或 pair，索引和预处理应作为可复用对象，而不是每次 binary dispatch 都重新建立。notshapely 已有 `PolygonQuery` stripes 和 `STRtree`/`Flatbush`，本轮已经为 `contains` 和 `intersects` 的 polygon-point 数组路径复用对象和 prepared query。
- 线程应放在批量 pair 或批量空间 join 层。对单个 polygon 的内部扫描加线程，启动、合并和结果排序成本很容易抵消收益。
- rattle-geo 的 parity 结果说明 robust predicates、NaN/Inf 和 invalid geometry 的行为必须单独验证。其实现也明确把部分 GEOS 行为复制为已知结果，并对某些 repair 输入返回错误，因此不能只看速度表。

## 本机公平基准与落地优化

### 环境与方法

本机为 Apple M4 Pro、macOS 27.3 arm64、Python 3.12.10、NumPy 2.5.5。通过 Homebrew 安装了 GEOS 3.15.1。zenc 编译器使用 zenc-geo 文档指定的提交 `071746b2609c62c27a9a2039c9d14efd2927c8c5`，以 release 模式编译。

### 编译选项核对

zenc-geo 的 release 编译命令使用 `-O3`，没有 LTO，也没有 `-march=native`。notshapely 的 CMake 配置原本是 `Release`，但 nanobind 的 `nanobind_add_module` 默认调用 `nanobind_opt_size`，于是生成的命令行是 `-O3 ... -Os`。在 clang 中后出现的 `-Os` 生效，这让我们的绑定和部分热路径采用了大小优化。

本轮给 `_core` 加入 nanobind 官方提供的 `NOMINSIZE` 选项。重建后的命令行只有 `-O3`，没有改变 C++17、异常、架构或 Python ABI。为避免把编译收益和算法改动混在一起，我在同一源码上分别重建 `-Os` 与 `-O3`，两次都使用相同 WKB 和相同 Python 脚本。受控单轮结果如下，单位为 ms。

| 操作 | `-Os`，N=10,000 | `-O3`，N=10,000 | `-Os`，N=100,000 | `-O3`，N=100,000 |
|---|---:|---:|---:|---:|
| WKB load | 2.567 | 2.131 | 33.809 | 30.402 |
| area | 0.141 | 0.127 | 1.528 | 1.404 |
| centroid | 0.849 | 0.715 | 10.122 | 9.265 |
| convex hull | 32.647 | 29.696 | — | — |
| point in polygon | 74.132 | 67.921 | 84.397 | 77.535 |
| intersection | 361.372 | 321.354 | — | — |
| buffer | 1200.151 | 1127.004 | — | — |

这组测量的 centroid 在 N=100,000 上受系统调度影响较大，不能当成固定收益。其余绑定密集型操作大多有 5%–20% 的改善。`-O3` 选项已保留在 `CMakeLists.txt`，因为它与 zenc 的 release 条件更接近，也更适合本库的计算型绑定代码。发布前仍需单独记录 wheel 体积和启动时间的变化。

两套程序读取同一批 zenc-geo `target/gen` 生成的 `polys.bin` 和 `points.bin`。数据使用 SplitMix64 seed 42、64 个顶点的星形 polygon、1000 列网格和 1,000,000 个点。zenc-geo 的 `run.sh 3 10 10000 100000` 同时运行 `zenc-geos` 和 `zenc-native`，每轮先热身，再做 10 次计时，最后取 3 轮中位数，脚本以 checksum 校验结果。notshapely 先用 `from_wkb` 物化完整 geometry，再对同一批对象做 NumPy batch 调用。

这仍然是实现层面的直接对比，接口层面存在明确差异。zenc-geo benchmark 把结果压成 checksum，不把结果 geometry 返回给调用者。zenc-native 只支持单环 polygon，交集和缓冲不生成完整输出对象，也不提供 GEOS 级 robust predicates 和 snapping。notshapely 返回完整的 NumPy/Mapbox geometry 结果，并保留通用几何、属性、空值和错误语义。因此表格用于定位实现差异，不能视为完全同接口的 API 竞赛。

### N=10,000 同机结果

单位为 ms。notshapely 为当前源码优化后的结果，zenc 两列来自同一轮 `run.sh`。

| 操作 | notshapely | zenc-geos | zenc-native | notshapely / zenc-geos | notshapely / zenc-native |
|---|---:|---:|---:|---:|---:|
| WKB load | 2.131 | 7.476 | 0.601 | 0.29x | 3.55x |
| area | 0.127 | 0.528 | 0.464 | 0.24x | 0.27x |
| centroid | 0.715 | 4.848 | 0.635 | 0.15x | 1.13x |
| convex hull | 29.696 | 45.860 | 17.959 | 0.65x | 1.65x |
| point in polygon，warm query | 67.921 | 119.654 | 67.256 | 0.57x | 1.01x |
| intersection | 321.354 | 694.145 | 39.654 | 0.46x | 8.10x |
| buffer 0.1 | 1127.004 | 994.710 | 187.756 | 1.13x | 6.00x |

### N=100,000 同机结果

这一轮的 notshapely overlay 输出对象较大，只保留了轻量操作。zenc-geo 的完整 native/GEOS 结果仍来自同一次脚本运行。

| 操作 | notshapely | zenc-geos | zenc-native | notshapely / zenc-geos | notshapely / zenc-native |
|---|---:|---:|---:|---:|---:|
| WKB load | 30.402 | 82.527 | 8.808 | 0.37x | 3.45x |
| area | 1.404 | 6.889 | 5.879 | 0.20x | 0.24x |
| centroid | 9.265 | 49.054 | 6.817 | 0.19x | 1.36x |
| point in polygon，warm query，1,000,000 点 | 77.535 | 267.387 | 70.558 | 0.29x | 1.10x |

### 已落地的 notshapely 优化

根据前一轮同数据 profile，`contains(polygons, points)` 和 `intersects(polygons, points)` 的主要浪费来自重复的 Python object pointer 到 `Node` 转换，以及相同 polygon 的 `PolygonQuery` 查找。当前源码增加了 `point_predicate_apply`，只对稳定的 polygon-array × point-array 形状启用。它复用连续重复的原始对象、Node 指针和 prepared query，其他几何类型、missing 值、广播形状和标量调用仍回到原有 kernel。

WKB reader 也会在已知环数、部件数时预留最终容器容量，避免多边形环和 GeometryCollection 的重复扩容。这个改动保持通用 WKB 支持，当前同机 load 仍约为 30 ms（N=100,000），没有把专用单环解析器的限制带入公共 API。

该路径还会统计同一 polygon 的连续点数。单点查询使用不建 stripes 的鲁棒 ring scan，多点查询使用现有 Y-stripe cache。查询构造、边界判定和一次性扫描现在位于 `include/operations.hpp` 的 `PointPredicateCache`，绑定层只保留 Python object identity、NumPy 广播和结果写出这些不可避免的适配工作。这样没有牺牲边界、洞、非有限坐标的判定规则，也避免为一次性单点 workload 付出完整索引构建成本。

构建方面，`CMakeLists.txt` 为 nanobind 扩展加入了 `NOMINSIZE`。这让 `_core` 的 C++ 绑定代码跟随 Release 的 `-O3`，避免 `-O3 ... -Os` 的后项覆盖。这个改动不改变算法和 API，只改变编译器优化目标。

在 `-Os` 构建的同一份 N=10,000 数据上，`contains` 从优化前约 82.4 ms 降到 73.0 ms，下降约 11%。N=100,000 从约 91.5 ms 降到 83.0 ms，下降约 9%。`intersects` 在相同 workload 上从约 81.3 ms 降到 66.8 ms，下降约 18%。最终切换到 `-O3` 后，表格中的完整批量结果进一步降到 67.7 ms 和 77.8 ms。完整测试保持通过。

### rattle-geo 与 notshapely 的直接差异

rattle-geo 的目标面更窄。它专门实现十个 OGC predicates、DE-9IM、validity、repair 和批量关系判断，把 buffer、intersection、union 交给 GEOS。notshapely 同时提供几何构造、编辑、I/O、索引和批量数组 API，关系运算是整个通用几何对象体系的一部分。

rattle-geo 仓库在 Xeon 8559C、1000 顶点 polygon 上报告 `area/area intersects` 为 4.68 µs，GEOS 为 9.82 µs，`relate` 为 21.1 µs，GEOS 为 29.5 µs，`area/point intersects` 为 0.21 µs，GEOS 为 1.02 µs。该项目要求 x86-64 Linux、AVX2 和 Rattle 编译器。Rattle pinned commit 没有 macOS/ARM target，本机没有强行模拟其运行环境，因此这些数值继续作为算法参考，未混入 M4 Pro 表格。

从代码结构看，rattle-geo 把线程放在 batch pair 层，单个关系调用的内部并行收益最多约 1.5x。notshapely 的数组关系函数当前由 `bindings/arrays.hpp` 的 `binary_apply` 逐 pair 取出 `Node` 后调用通用 kernel。此次优化已经覆盖最常见的 polygon-point 谓词路径。下一步可以把同样的缓存策略扩展到 `covers`、`within` 和 `covered_by`，但需要分别验证点在左侧或右侧时的 boundary 语义。

## 当前调优判断

**结论是 notshapely 不需要全面重写，但需要继续针对 workload 做局部优化。**

1. **已完成 polygon-array × point-array 快路径。** 当前 warm contains/intersects 已经接近 zenc-native 的 checksum 速度，同时保留完整布尔数组和现有语义。cold 查询也加入了按连续点数选择线性扫描或 stripes 的自适应路径。
2. **WKB 仍有结构性差距。** 当前已在核心 reader 中为已知数量的环和部件预留容量，较大的差距仍来自 zenc-native 的单环约束、少量字段和不创建 Mapbox 对象。下一步可增加内部连续坐标视图，但不应替换通用 `from_wkb`。
3. **overlay 先继续 profile。** zenc-native 的 intersection 和 buffer 分别快约 9 倍和 6 倍，但它不返回几何对象，也省略了鲁棒性工作。notshapely 的目标应放在输出分配、scratch 初始化和批量调度，不能直接追逐 checksum kernel 的数字。
4. **Flatbush 大窗口仍是索引热点。** 本机 100,000 项大覆盖率搜索为约 106 µs，geoindex-rs 约 26 µs。应记录节点访问数、候选数和结果写出时间，再决定树布局或批量返回是否需要改变。
5. **把 rattle-geo 的 predicate 经验扩展成固定基准。** 增加 `relate`、`intersects`、`covers`、`contains` 的 scalar、object-array、prepared/index workload，并继续用 GEOS parity tests 覆盖 holes、multipolygon、退化边界、NaN/Inf、invalid geometry 和空值广播。

## 验证与限制

- 完整测试结果为 **6697 passed, 13 warnings**。
- `make lint` 通过 ruff、ruff-format、cmake-format 和 clang-format。`make package` 也通过，wheel 含 `_core/__init__.pyi`、`_core/extras.pyi` 和 `py.typed`。
- `make benchmark_spatial` 的 60 项空间测试通过。`-O3` 构建下 Flatbush 100,000 项小窗口搜索约 0.405 µs，大覆盖率搜索约 106.241 µs，1024 个小窗口 batch 约 160.308 µs。
- zenc-geo 的 GEOS/native 双路径在本机以 `all checksums agree` 结束。
- 两个外部项目和本地同机实验主要使用合成星形多边形，真实数据的 holes、multipolygons、顶点数分布、无效几何和边界退化仍未覆盖。
- zenc-native 与 notshapely 的结果工作量不同，zenc-geos 也只保留 checksum。表格用于定位实现差异，不是同层级 API 评分。
- rattle-geo 需要 x86-64 Linux、AVX2 和 Rattle，本机没有复现其可执行程序。报告中的 rattle 数值来自仓库结果文件。
