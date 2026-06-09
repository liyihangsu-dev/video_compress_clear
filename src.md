# B570 视频压缩 SDK 源码详解文档

<!-- 本文档对项目中每个关键源码文件的功能进行详细说明。  -->
  <!-- 输入 H.264/H.265 压缩包（已经是码流）
    → oneVPL B570 硬件解码 → NV12 Surface
    → HybridTSRQ 算法层（这是项目自研的）
        → FastAnalyzer 快速分析（亮度/边缘/运动）
        → HeavyRoiAnalyzer 运动前景分析（车辆/车牌/标牌） 
        → TemporalQpController 时域 QP（I/P/B 各用多少）
        → SpatialQpController 空域 QP（MBQP map）
        → QualityGuard SSIM 守护
    → oneVPL B570 硬件编码（使用 MBQP map）
    → 输出 HEVC 码流 -->

<!-- H.264/H.265 码流
→ oneVPL B570 硬件解码 → NV12 Surface

→ HybridTSRQ 算法层
    → FastAnalyzer 快速分析（亮度/边缘/运动）
    → HeavyRoiAnalyzer 运动前景分析（车辆/车牌/标牌） ❌ 替换为 YOLO
    → TemporalQpController 时域 QP（I/P/B）
    → SpatialQpController 空域 QP（MBQP map）
    → QualityGuard SSIM 守护
→ oneVPL B570 硬件编码（使用 MBQP map）
→ 输出 HEVC 码流 -->
---

## 1. API 层（对外接口）

### `include/mfx50rt.h`

完整 C API 头文件，定义了 SDK 所有公开类型和函数接口（460行）。这是 HybridTSRQ 主线的底层 ABI。

**核心类型定义：**

| 类型 | 说明 |
|---|---|
| `MFX50RT_Handle` | 编码器句柄，`void*` 抽象 |
| `MFX50RT_Config` | 完整配置结构，含 backend/pipeline/algo/runtime 四个子配置 |
| `MFX50RT_InputPacket` | 输入压缩包（H.264/H.265） |
| `MFX50RT_OutputPacket` | 输出压缩包（HEVC），含 QP 统计、帧类型等元数据 |
| `MFX50RT_Capabilities` | 硬件能力探测结果 |
| `MFX50RT_RouteStats` | 单路统计（fps/压缩率/QP分位/SSIM/延迟等） |
| `MFX50RT_GlobalStats` | 全局统计（总fps/总吞吐/内存占用） |
| `MFX50RT_DecisionTrace` | 每帧决策痕迹（QP/mbqp/ROI/特征值） |
| `MFX50RT_Event` | 异步事件通知（scene_cut/force_idr/quality_guard 等） |

**核心 API 函数：**

```c
MFX50RT_GetVersion()                    // 返回版本字符串 "0.6.0-hybridtsrq"
MFX50RT_StatusString(status)            // 错误码转字符串
MFX50RT_DefaultConfig(cfg)              // 填充默认配置
MFX50RT_Create(cfg, &handle)           // 创建编码器实例
MFX50RT_CreateFromJson(json, is_path)  // 从 JSON 文件/字符串创建
MFX50RT_QueryCapabilities(backend, caps) // 探测硬件能力
MFX50RT_GetEffectiveConfig(handle)      // 获取实际生效配置
MFX50RT_PushPacket(handle, packet)     // 推送输入包
MFX50RT_PollPacket(handle, packet, ms)  // 拉取输出包
MFX50RT_Flush(handle, stream_id)        // 刷新指定路或全部路
MFX50RT_Close(handle)                   // 销毁编码器
MFX50RT_UpdateQualityMetric(handle)     // 上报 SSIM/PSNR/VMAF 指标
MFX50RT_GetRouteStats(handle, sid)      // 获取单路统计
MFX50RT_GetGlobalStats(handle)          // 获取全局统计
MFX50RT_GetDecisionTrace(handle, sid)   // 获取决策痕迹
MFX50RT_SetOutputCallback(handle, cb)  // 设置输出回调
MFX50RT_SetEventCallback(handle, cb)    // 设置事件回调
```

**Profile 枚举：**
```c
MFX50RT_PROFILE_SAFE = 0                  // 安全模式
MFX50RT_PROFILE_BALANCED = 1              // 平衡模式
MFX50RT_PROFILE_TARGET_90_SSIM_GUARD = 2 // 目标90%压缩率，SSIM Guard 保护
MFX50RT_PROFILE_MAX_COMPRESSION = 3      // 最大压缩率
MFX50RT_PROFILE_LOW_LATENCY = 4          // 低延迟
MFX50RT_PROFILE_CUSTOM = 100              // 自定义
```

**Strategy（控制策略）：**
```c
MFX50RT_STRATEGY_AUTO = 0           // 自动选择
MFX50RT_STRATEGY_MBQP_CQP = 1       // MBQP 宏块QP控制
MFX50RT_STRATEGY_ROI_DELTA_QP = 2   // ROI delta QP 区域保护
MFX50RT_STRATEGY_GLOBAL = 3          // 全局 QP（无 MBQP/ROI）
```

---

### `mfx50_realtime.h` / `mfx50_realtime.cpp`

旧版实时编码 C API（`MFX50RT_*` 前缀），与 `include/mfx50rt.h` 并存。当前主线已迁移到 `mfx50rt.h`，此文件保留用于兼容。

**主要结构：**
- `MFX50RT_Config`：配置（route_count/fps/码率/QP/profile 等）
- `MFX50RT_Packet`：输入压缩包
- `MFX50RT_RawFrame`：NV12/P010 原始帧（上游已解码场景）
- `MFX50RT_EncodedPacket`：输出压缩包
- `MFX50RT_Stats`：详细统计（预处理帧数/MBQP 帧数等）

**核心函数：**
```c
MFX50RT_Create(cfg, &handle)     // 创建实例
MFX50RT_PushPacket(h, pkt)       // 推送 H.264/H.265 包
MFX50RT_PushFrame(h, frame)      // 推送 NV12 原始帧
MFX50RT_PollPacket(h, out)       // 拉取 HEVC 输出
MFX50RT_Flush(h)                 // 刷新
MFX50RT_Close(h)                 // 关闭
MFX50RT_GetStats(h, stats)       // 统计
MFX50RT_SetOutputCallback(h, cb) // 输出回调
MFX50RT_SetLogCallback(h, cb)    // 日志回调
```

**Profile 枚举（Legacy）：**
```c
MFX50_PROFILE_THROUGHPUT_ONLY = 0      // 速度优先：QP32/GOP60
MFX50_PROFILE_QUALITY_90_NEAR = 1      // 质量优先候选
MFX50_PROFILE_COMPRESS_85_PROBE = 2    // 85% 压缩候选
MFX50_PROFILE_COMPRESS_90_PROBE_* = 4-7 // 90% 压缩探测档位
```

---

### `mfx50_encoder.h` / `mfx50_encoder.cpp`

离线/压测 C API（`MFX50_*` 前缀），用于多路并发 benchmark，不作为实时业务 SDK。

**主要结构：**
- `MFX50_Config`：离线配置（route_count/frames_per_route/设备列表）
- `MFX50_RouteStats`：单路压测结果
- `MFX50_Stats`：总压测结果

**核心函数：**
```c
MFX50_Create(cfg, &handle)
MFX50_EncodeFile(handle, input_path, output_path)
MFX50_GetStats(handle, stats)
MFX50_Close(handle)
```

---

## 2. 底层 ABI API 实现

### `src/api/mfx50rt_api.cpp`（1468行）

`include/mfx50rt.h` 中所有 `MFX50RT_*` 函数的实现，是 SDK 的核心入口文件。

**内部结构：**

| 结构 | 说明 |
|---|---|
| `PendingPacket` | 待处理的输入包，含 PTS 和入队时间戳 |
| `OutputPacketHandle` | 输出包持有者，管理 `std::vector<uint8_t>` 生命周期 |
| `RouteContext` | 单路上下文：HybridTSRQController + 线程 + 队列 + 统计 |
| `MFX50RT_Context` | 全局上下文：配置 + 所有路由 + 输出队列 + 回调 + RealtimeBackend |

**关键流程：**

1. **`MFX50RT_Create`**: 验证配置 → 探测硬件能力 → 创建 RealtimeBackend（若 oneVPL 可用）→ 为每路创建 RouteContext + HybridTSRQController → 注册 MBQP 回调 → 启动工作线程

2. **`MFX50RT_PushPacket`**: 接收输入包 → 检查队列深度 → 压入对应路 input_queue → 通知工作线程；若同步模式则直接调用 `process_packet`

3. **`process_packet`**: 关键函数。调用 `route->controller.decideFromYPlane()` 获取 HybridTSRQDecision → 填充输出包 → 更新统计 → 入输出队列

4. **`hybrid_frame_decision_callback`**: oneVPL 编码前的回调。调用 `HybridTSRQController.decideFromYPlane()` 分析 Y 平面 → 决定 QP/MBQP/ROI → 填充 `MFX50RT_InternalEncodeDecision`

5. **`MFX50RT_PollPacket`**: 从输出队列取包；若启用了 RealtimeBackend 则先 drain outputs

6. **`MFX50RT_Flush`**: 等待所有路 idle → 调用 RealtimeBackend flush → drain 所有输出 → 发 EOS 事件

**JSON 配置解析：** 内置轻量 JSON 解析器（`section_for`/`json_string`/`json_int`/`json_float`/`json_boolish`），支持从 JSON 文件创建编码器

**MBQP 复用机制：** `mbqp_reuse_interval` 决定每隔多少帧重新计算一次 MBQP，中间帧复用缓存决策，减少 CPU 开销

---

## 3. HybridTSRQ 算法核心

> HybridTSRQ = Hybrid Temporal/Spatial QP with ROI analysis — 混合时/空 QP 控制 + ROI 分析

### `src/algo/hybridtsrq/hybridtsrq_types.h`

所有 HybridTSRQ 相关类型定义，是算法模块的"数据纲要"。

**CTU 块分类（`CtuBlockClass`）：**
```cpp
StrongRoi = 0           // 强 ROI：车牌/车头车尾核心
WeakRoi = 1             // 弱 ROI：一般运动车辆
EdgeTextureRoi = 2      // 边缘纹理 ROI
HighTextureBackground = 3 // 高纹理背景（不保护）
HardSceneBackground = 4 // 困难场景背景
Transition = 5          // 过渡区域
NormalBackground = 6     // 正常背景
FlatBackground = 7      // 平坦背景（最激进压缩）
```

**场景模式（`SceneMode`）：**
```cpp
Default = 0           // 默认
LowRiskStatic = 1     // 低风险静态
SparseMidTexture = 2   // 稀疏中度纹理
LargeRoi = 3          // 大面积 ROI
HighTextureBackground = 4 // 高纹理背景
HardSceneRisk = 5      // 困难场景
QualityRecovery = 6    // 质量恢复
```

**核心数据结构：**

| 结构 | 说明 |
|---|---|
| `FastFrameFeatures` | 快速分析结果：mean_luma/edge_density/noise_score/motion_score/hard_score 等 |
| `RoiBox` | ROI 矩形框：坐标 + 置信度 + 类型 |
| `RoiAnalysisResult` | ROI 分析结果：前景比例/CTU 分类矩阵/运动向量 |
| `CtuMap` | CTU 级重要性 map 和分类 |
| `QpMap16x16` | 16x16 块级 QP map |
| `QpDistributionStats` | QP 分位统计（p10/p50/p90/p95/直方图） |
| `RegionBlockStats` | 各区域块占比统计 |
| `TemporalQpDecision` | 时域 QP 决策：qpi/qpp/qpb/force_idr |
| `SpatialQpDecision` | 空域 QP 决策：mbqp_map/roi_boxes/场景模式 |
| `HybridTSRQDecision` | 完整决策：temporal + spatial + strategy |
| `QualityState` | 质量状态：avg_ssim/min_ssim/p5_ssim/guard 激活状态 |

---

### `src/algo/hybridtsrq/hybridtsrq_controller.h` / `.cpp`

HybridTSRQ 算法总控制器，协调 `FastAnalyzer`、`HeavyRoiAnalyzer`、`TemporalQpController`、`SpatialQpController`、`StaticReuseGate`、`QualityGuard` 六个子模块。

**`configure`**：初始化所有子模块，从 `MFX50RT_Config` 获取配置参数

**`decideFromYPlane` / `decideFromNV12`**：每帧入口，按序执行：
1. `fast_.analyzeYPlane()` — 快速特征提取（亮度/边缘/噪声/运动）
2. `quality_.advanceFrame()` — 推进质量 Guard 状态
3. `heavy_.analyzeNV12()` — 若 `shouldAnalyze()` 为 true，执行重型 ROI 分析
4. `temporal_.decide()` — 时域 QP 决策（I/P/B QP 值、force_idr）
5. `spatial_.decide()` — 空域 QP 决策（MBQP map、ROI 框）
6. `static_reuse_.decide()` — 静态帧复用候选判断
7. `trace_.push()` — 记录决策痕迹

**`updateQualityMetric`**：外部上报 SSIM/PSNR/VMAF 指标给 QualityGuard

**`recordEncodeControlResult`**：接收编码器实际执行结果（MBQP 是否真正 attach），更新 trace

---

### `src/algo/hybridtsrq/fast_analyzer.h` / `.cpp`

快速帧分析器，在编码前回调中被调用，开销极低。

**`analyzeYPlane` 提取的特征：**

| 特征 | 说明 |
|---|---|
| `mean_luma` | Y 平面平均亮度 |
| `luma_delta` | 与前一帧亮度差值 |
| `edge_density` | 低分辨率下边缘密度（梯度法） |
| `noise_score` | 噪声评分（高频能量占比） |
| `motion_score` | 运动评分（帧间差分） |
| `scene_cut_score` | 场景切换评分 |
| `hard_score` | 困难度综合评分 |

**实现要点：** 仅在 Y 平面低分辨率采样（步进跳读），不涉及色度，不落盘，O(1) 复杂度

---

### `src/algo/hybridtsrq/heavy_roi_analyzer.h` / `.cpp`

重型 ROI 分析器，按间隔运行（非每帧），检测交通监控中的高价值区域。

**`analyzeNV12` 流程：**

1. **`downsample`**：将 Y UV 下采样到低分辨率（约 160x90）
2. **`buildForegroundMask`**：帧差法 + 阈值生成前景掩码
3. **`morphOpen`**：形态学开运算去除噪点
4. **`buildCtuFeatures`**：为每个 CTU（64x64）计算：
   - 前景占比（`ctu_foreground`）
   - 边缘密度（`ctu_edge`）
   - 纹理复杂度（`ctu_texture`）
   - 运动强度（`ctu_motion`）
   - 重要性评分（`ctu_importance`）
5. **`extractRois`**：连通域分析提取车辆 ROI
6. **`extractTextSignRois`**：文字/标牌 ROI 提取（宽高比 + 位置 + 边缘密度过滤）

**交通流专用逻辑：**
- `isTrafficCorridorPixel()`：排除路面纹理
- `isLaneMarkCandidate()`：车道线候选过滤
- `isTextSignZonePixel()`：文字/标牌区域判断

**`shouldAnalyze`**：根据 `frames_until_next_` 计数器控制运行间隔；过载时自动增加间隔

---

### `src/algo/hybridtsrq/temporal_qp_controller.h` / `.cpp`

时域 QP 控制器，决定 I/P/B 帧的 QP 值和是否强制 IDR。

**`decide` 决策逻辑：**
- 根据 `profile_`（SAFE/BALANCED/TARGET_90_SSIM_GUARD 等）选择 `HybridTsrqQpTuning`
- 根据 `features`（亮度/运动/困难度）和 `quality`（SSIM Guard 状态）调整 QP
- `quality_guard_temporal_delta`：当 QualityGuard 激活时，临时降低 QP 改善质量
- `force_idr`：场景切换或 quality guard 触发时请求关键帧
- `idr_cooldown`：IDR 后进入冷却期，防止连续 IDR

---

### `src/algo/hybridtsrq/spatial_qp_controller.h` / `.cpp`

空域 QP 控制器，在 `TemporalQpDecision` 基础上构建 MBQP map。

**`decide` 决策逻辑：**
- 根据 `strategy_`（MBQP_CQP / ROI_DELTA_QP / GLOBAL）选择路径
- 构建 16x16 块级 QP map，根据 CTU 分类为每块分配 QP
- 调用 `ClassQpTable`（由 `tuning_profile.cpp` 构建）确定每类块的 delta_qp/min_qp/max_qp
- 执行 QP 平滑（相邻块 delta 不超过 `max_neighbor_delta`）
- 输出 `QpMap16x16` 和 `QpDistributionStats`（分位统计）

---

### `src/algo/hybridtsrq/quality_guard.h` / `.cpp`

SSIM 质量守护器，防止压缩率过高导致质量崩溃。

**工作原理：**
- 维护一个滚动采样队列（`samples_`）
- `update()`：接收外部上报的 SSIM 和压缩率
- `advanceFrame()`：每帧推进，根据当前 QP 和 SSIM 决定是否激活保护
- `recompute()`：重新计算质量状态（avg_ssim/p5_ssim/min_ssim）
- **激活条件**：`avg_ssim < avg_ssim_target_` 或 `p5_ssim < min_ssim_guard_`
- **保护动作**：通知 TemporalQpController 临时降低 QP

---

### `src/algo/hybridtsrq/static_reuse_gate.h` / `.cpp`

静态帧复用门控，判断当前帧是否可以复用前一帧的编码结果。

**`decide` 逻辑：**
- `consecutive_static_frames`：连续静态帧计数
- `risk_score`：基于 `edge_density` + `motion_score` + `noise_score` 评估复用风险
- 若 `risk_score` 低且连续静态帧足够多，标记为 `candidate = true`
- 用于 skip 编码或复用 QP map，减少计算量

---

### `src/algo/hybridtsrq/tuning_profile.h` / `.cpp`

QP 调优参数配置，根据 policy 生成不同场景的 `ClassQpTable`。

**`HybridTsrqQpTuning` 包含两套参数：**
1. **绝对 QP 参数**（`absolute_*_qp`）：每类区域的绝对 QP 值
2. **Delta QP 参数**（`*_delta`）：相对于 anchor QP 的偏移

**`ClassQpTable` 场景表：**
| 表名 | 适用场景 |
|---|---|
| `default_class_table` | 默认 |
| `low_risk_static_table` | 低风险静态 |
| `sparse_mid_texture_table` | 稀疏中度纹理 |
| `large_roi_table` | 大面积 ROI |
| `high_texture_background_table` | 高纹理背景 |
| `hard_scene_risk_table` | 困难场景 |
| `quality_recovery_table` | 质量恢复 |

**`tuning_from_policy`**：根据 `MFX50RT_AlgoPolicy` 的 profile 映射到对应的 `HybridTsrqQpTuning`

**`is_hard_scene_for_qp_guard`**：判断当前帧是否属于"困难场景"（高纹理 + 高边缘）

---

### `src/algo/hybridtsrq/decision_trace.h` / `.cpp`

决策痕迹记录器，用于调试和诊断。

**`DecisionTraceBuffer`**：循环缓冲区（默认 256 帧），记录每帧的完整决策信息：
- QP 决策（qpi/qpp/qpb/anchor_qp）
- 空域决策（spatial_avg_qp/min_qp/max_qp/mbqp 块数）
- 特征值（edge_density/motion_score/noise_score）
- 区域占比（roi_block_ratio/foreground_ratio 等）
- 质量 Guard 状态
- 编码器实际执行结果

**`updateEncodeControl`**：编码完成后，用实际 `qp_avg/qp_min/qp_max` 更新 trace

---

### `src/algo/hybridtsrq/qp_map.h` / `.cpp`

16x16 MBQP map 的构建和操作工具。

**主要功能：**
- `QpMapBuilder`：从 `CtuMap` 和 `ClassQpTable` 构建完整 QP map
- `smoothQpMap`：相邻块 QP 平滑（防止视觉 artifacts）
- `summarizeQpMap`：统计 QP 分布（min/max/avg/p10/p50/p90/p95）

---

## 4. oneVPL 后端适配层

### `src/backend/onevpl/onevpl_backend.h` / `.cpp`

oneVPL 硬件能力探测。

**`queryConservativeCapabilities`**：保守能力集（不实际探测硬件），MBQP/ROI 返回不支持

**`queryRealCapabilities`**：真实硬件探测：
1. 打开 VA device（`/dev/dri/renderD129` 或 `renderD128`）
2. 创建 VPL session 并设置 VA display
3. 尝试 HEVC CQP 编码器初始化
4. 尝试 HEVC CQP + MBQP 编码器初始化
5. 根据实际初始化结果填充 `MFX50RT_Capabilities`

---

### `src/backend/onevpl/onevpl_realtime_adapter.h` / `.cpp`

oneVPL 实时编码器适配器，是 `libmfx50_realtime.so` 的核心实现。

**核心功能：**
- 封装 legacy `mfx50_realtime` DLL 的 dlopen 加载
- `pushPacket`：H.264/H.265 packet → oneVPL decode → encode → 输出 HEVC
- `pollOne` / `pollAll`：轮询编码完成包
- `flush`：刷新流水线

**回调注册：**
- `setFrameDecisionCallback`：注册 `MFX50RT_InternalFrameDecisionCallback`，在 EncodeFrameAsync 提交前被调用，填充 QP/MBQP/ROI
- `setEncodeControlEventCallback`：编码完成后接收事件（MBQP 是否真正 attach）

**Legacy 兼容层：** 通过函数指针表调用旧版 `MFX50RT_*` 接口（Create/PushPacket/PollPacket/Flush/Close）

---

### `src/backend/onevpl/onevpl_realtime_internal.h`

内部 ABI，用于 oneVPL 编码回调和 SDK 之间的数据交换。

**核心结构：**

| 结构 | 说明 |
|---|---|
| `MFX50RT_InternalSurfaceView` | 编码前 surface 视图（Y 平面指针/宽高/PTS） |
| `MFX50RT_InternalEncodeDecision` | 编码决策输出（QPI/QPP/QPB/MBQP map/ROI 列表） |
| `MFX50RT_InternalEncodeControlEvent` | 编码控制事件（实际 attach 的 QP 信息） |

**回调签名：**
```c
// 每帧编码前回调：分析 surface，输出编码决策
typedef int (*MFX50RT_InternalFrameDecisionCallback)(
    void* opaque,
    const MFX50RT_InternalSurfaceView* surface,
    MFX50RT_InternalEncodeDecision* decision);

// 编码完成后回调：告知 MBQP 是否真正 attach
typedef void (*MFX50RT_InternalEncodeControlEventCallback)(
    void* opaque,
    const MFX50RT_InternalEncodeControlEvent* event);
```

---

### `src/backend/onevpl/onevpl_mbqp_adapter.h` / `.cpp`

MBQP map 到 oneVPL 内部编码决策的适配层。

**`summarizeMbqpMap`**：从 `QpMap16x16` 提取 min/max/avg QP 统计

**`fillInternalMbqpDecisionFromMap`**：将 `HybridTSRQDecision` 中的 `QpMap16x16` 填入 `MFX50RT_InternalEncodeDecision` 的 MBQP buffer

**`fillInternalForceMbqpPattern`**：调试用，强制填充固定 QP pattern（如"checkerboard"）

---

### `src/backend/onevpl/onevpl_roi_adapter.h` / `.cpp`

ROI 矩形到 oneVPL 内部 ROI 列表的适配层。

---

## 5. 场景分析与预处理

### `src/algo/mfx50_scene_analyzer.h` / `.cpp`

帧场景快速分析器（`mfx50_realtime` 旧版管线使用）。

**`analyzeNv12YPlane` 输出 `FrameAnalysis`：**
```cpp
struct FrameAnalysis {
    uint64_t frameIndex;        // 帧索引
    int64_t pts;               // PTS
    float flatScore;           // 平坦度
    float motionScore;         // 运动评分
    float noiseScore;          // 噪声评分
    float edgeScore;           // 边缘评分
    float sceneCutScore;       // 场景切换评分
    float hardScore;           // 困难度
    int suggestedProfile;      // 建议 profile
    int suggestedQpDelta;      // 建议 QP 偏移
    int suggestedSmoothScaleFactor; // 建议缩放因子
    int suggestedDenoiseStrength;   // 建议降噪强度
    int suggestForceIdr;      // 是否建议 IDR
};
```

---

### `src/algo/mfx50_preprocess.h` / `.cpp`

视频预处理模块，在编码前对 NV12 帧进行优化。

**三个预处理函数：**

| 函数 | 作用 |
|---|---|
| `mfx50_preprocess_smooth_scale_nv12` | 平滑缩放，减少高频细节（可降低码率） |
| `mfx50_preprocess_semantic_smooth_nv12` | 语义平滑，保护边缘同时平滑平坦区域 |
| `mfx50_preprocess_denoise_nv12` | 时域降噪，减少噪声（帧间滤波） |

---

### `src/algo/mfx50_mbqp_builder.h` / `.cpp`

MBQP map 构建工具（`mfx50_realtime` 旧版管线使用）。

**`buildNeutralMbqpMap`**：构建全统一 QP 的 MBQP map（用于 base QP）

---

### `src/algo/mfx50_adaptive_decision.h` / `.cpp`

自适应决策模块，根据场景分析结果选择 profile 和 QP 偏移。

**`decideAdaptiveProfile`**：输入 `FrameAnalysis`，输出 `AdaptiveDecision`（profile/qpDelta/smoothScaleFactor/denoiseStrength/forceIdr）

---

### `src/algo/mfx50_algo_config.h` / `.cpp`

算法配置结构的管理工具。

---

## 6. 核心数据结构和工具

### `src/core/mfx50_output_queue.h` / `.cpp`

线程安全的输出包队列。

**`OutputQueue`**：
- `push()`：入队（加锁）
- `poll()`：出队（阻塞等待，可设置超时）
- `drainAll()`：清空队列
- `size()` / `empty()`：队列状态

底层是 `std::deque<OutputPacket>` + `std::mutex` + `std::condition_variable`

---

### `src/algo/mfx50_policy.cpp`（policy 库）

独立的 QP/ROI 策略决策库，可被外部流水线直接调用。

**`MFX50_PolicyContext`**：策略上下文（含配置和日志回调）

**`MFX50_PolicyStream`**：每路流的状态（features/metadata/stats）

**核心函数：**
```c
MFX50_PolicyCreate(ctx, &stream)     // 创建策略流
MFX50_PolicyAnalyzeFrame(stream, f)   // 分析帧特征
MFX50_PolicyDecideQp(stream, ctx)     // 决策 QP
MFX50_PolicyGetRois(stream, rois)     // 获取 ROI 列表
MFX50_PolicyGetStats(stream, stats)   // 获取统计
MFX50_PolicyDestroy(stream)          // 销毁
```

---

## 7. 示例程序

### `examples/simple_transcode.c`

最基础的 oneVPL 转码示例：创建 session → 设置参数 → 循环 decode + encode → 关闭。

### `examples/create_from_json.cpp`

演示如何从 JSON 配置文件创建 `MFX50RT_Handle` 并执行编码。

### `examples/query_capabilities.cpp`

演示如何探测 oneVPL 硬件能力（支持的编码格式/分辨率/速率控制方法等）。

### `examples/async_45_routes.cpp`

演示如何创建 45 路异步编码 session 并同时处理。

### `examples/bench_real_45_files.cpp`

45 路真实文件 benchmark：从 manifest 读取文件列表 → 批量编码 → 统计 fps/压缩率。

### `examples/decision_trace_demo.cpp`

演示如何使用 `MFX50RT_GetDecisionTrace` 获取决策痕迹并打印。

### `examples/policy_decision_demo.c`

演示直接调用 `libmfx50_policy.so` 策略库，绕过编码器独立做 QP/ROI 决策。

---

## 8. 测试程序

| 测试文件 | 覆盖范围 |
|---|---|
| `tests/test_hybridtsrq.cpp` | HybridTSRQController 全流程 |
| `tests/test_hybridtsrq_tuning.cpp` | tuning profile 参数 |
| `tests/test_qp_map.cpp` | QP map 构建和平滑 |
| `tests/test_onevpl_mbqp_adapter.cpp` | MBQP adapter |
| `tests/test_heavy_roi_analyzer.cpp` | Heavy ROI 分析器 |
| `tests/test_quality_guard.cpp` | Quality Guard 逻辑 |
| `tests/test_static_reuse_gate.cpp` | 静态复用门控 |
| `tests/test_mfx50_preprocess.cpp` | 预处理函数 |
| `tests/test_policy_api.c` | Policy API |
| `tests/test_public_header.c` | 公开头文件 C ABI 兼容性 |

---

## 9. 源码结构总览图

```
src/
├── api/
│   └── mfx50rt_api.cpp           # MFX50RT_* ABI 实现（核心入口）
├── algo/
│   ├── hybridtsrq/               # HybridTSRQ 算法核心
│   │   ├── hybridtsrq_controller.cpp  # 总控制器
│   │   ├── hybridtsrq_types.h    # 所有类型定义
│   │   ├── fast_analyzer.cpp     # 快速帧分析
│   │   ├── heavy_roi_analyzer.cpp # 重型 ROI 分析
│   │   ├── temporal_qp_controller.cpp # 时域 QP
│   │   ├── spatial_qp_controller.cpp # 空域 QP / MBQP
│   │   ├── quality_guard.cpp      # SSIM 质量守护
│   │   ├── static_reuse_gate.cpp  # 静态帧复用
│   │   ├── tuning_profile.cpp     # QP 调优参数
│   │   ├── decision_trace.cpp    # 决策痕迹记录
│   │   └── qp_map.cpp            # QP map 工具
│   ├── mfx50_scene_analyzer.cpp  # 场景分析（旧版）
│   ├── mfx50_mbqp_builder.cpp    # MBQP 构建（旧版）
│   ├── mfx50_adaptive_decision.cpp # 自适应决策
│   ├── mfx50_preprocess.cpp      # 预处理
│   └── mfx50_algo_config.cpp     # 算法配置
├── backend/onevpl/               # oneVPL 硬件适配层
│   ├── onevpl_backend.cpp        # 硬件能力探测
│   ├── onevpl_realtime_adapter.cpp # 实时编码器适配
│   ├── onevpl_realtime_internal.h  # 内部 ABI
│   ├── onevpl_mbqp_adapter.cpp   # MBQP 适配
│   └── onevpl_roi_adapter.cpp    # ROI 适配
├── core/
│   └── mfx50_output_queue.cpp    # 输出队列
└── policy/
    └── mfx50_policy.cpp          # 独立策略决策库
```

---

## 10. 关键数据流

```
MFX50RT_PushPacket()
  → RouteContext::input_queue
  → worker_loop() [async mode]
  → process_packet()
  → HybridTSRQController::decideFromYPlane()
      → FastAnalyzer::analyzeYPlane()           [快速特征]
      → QualityGuard::advanceFrame()            [质量状态]
      → HeavyRoiAnalyzer::analyzeNV12()         [ROI分析，低频]
      → TemporalQpController::decide()          [I/P/B QP + IDR]
      → SpatialQpController::decide()           [MBQP map + ROI]
      → StaticReuseGate::decide()               [复用判断]
      → DecisionTraceBuffer::push()             [记录]
  → 输出包填充 + 统计更新
  → enqueue_output()
  → MFX50RT_PollPacket()
```

```
oneVPL 编码回调（若启用 MBQP_CQP strategy）:
  → hybrid_frame_decision_callback()
  → HybridTSRQController::decideFromYPlane()
  → fillInternalMbqpDecisionFromMap() [填入 oneVPL buffer]
  → oneVPL 编码器使用 MBQP map 编码
  → hybrid_encode_control_event_callback() [接收结果]
  → DecisionTraceBuffer::updateEncodeControl()
```

---

## 11. 示例脚本（examples/b570_fastpath）

### `b570_policy_env.sh`

这个脚本本身不执行实际任务，它只是一个"配置包"。每次跑转码之前，都需要先加载它，它会设置好所有算法参数，比如车牌用什么 QP 保护、路面用什么 QP 压缩、分析间隔多少帧等。就好像跑步之前先系好鞋带、调好呼吸。

**导出的环境变量：**
```bash
MFX50RT_SAMPLE_HYBRIDTSRQ=1              # 启用 HybridTSRQ ROI
MFX50RT_SAMPLE_HYBRIDTSRQ_ROI_ONLY=1     # 只用 ROI，不乱跳全局 QP
MFX50RT_SAMPLE_HYBRIDTSRQ_DISABLE_FRAME_QP=1  # 禁用复杂逐帧自适应 QP
MFX50RT_SAMPLE_HYBRIDTSRQ_HEAVY_INTERVAL=5     # 重分析每 5 帧
MFX50RT_SAMPLE_MBQP_REUSE_INTERVAL=30          # MBQP 跨帧复用间隔
MFX50RT_SAMPLE_ROI_ANALYZE_INTERVAL=30         # ROI 分析每 30 帧
MFX50RT_SAMPLE_ROI_DELTA_QP=-4           # 普通 ROI delta QP
MFX50RT_SAMPLE_PLATE_ROI_DELTA_QP=-12    # 车牌 ROI delta QP
MFX50RT_SAMPLE_PLATE_ROI_MARGIN=24       # 车牌保护框扩边
MFX50RT_SAMPLE_MBQP_SAFE_MAX=38          # 背景 QP 上限
```

其他脚本执行前都会先 `source` 这个文件，确保算法参数一致。

---

### `run_45_from_mp4_dir.sh` — 一键入口脚本

这是一个**完整流程的一键入口**，你给它一堆 MP4 文件，它帮你把事情全部办完：

```
MP4 目录 (45 个 H.264 MP4)
  → ffmpeg demux → AnnexB H.264
  → run_45_from_h264_dir.sh (B570 45路编码)
  → ffmpeg mux → HEVC MP4
```

**流程：**
1. 找到目录里前 45 个 MP4 文件
2. 用 `ffmpeg -bsf h264_mp4toannexb` 提取成 `.h264` 文件
3. 调用 `run_45_from_h264_dir.sh` 执行 B570 转码
4. 将输出的 `.h265` 用 ffmpeg 封装成 MP4

---

### `run_45_from_h264_dir.sh` — 直接用 H.264 文件跑 45 路

如果你已经有处理好的 H.264 裸文件，不想再从 MP4 重新拆，就用这个。它直接拿 H.264 文件喂给 B570，转成 HEVC 输出。

这个脚本会生成一个 `.par` 文件，里面写了每一路的输入输出路径和参数，然后一次性跑 45 路并发转码。

**生成的每路参数：**
```bash
-hw -device /dev/dri/renderD129   # 硬件 + B570
-i::h264 input.h264               # 输入 H.264
-o::h265 output.h265              # 输出 HEVC
-u veryfast                       # 编码速度 preset
-async 2                          # 异步深度
-MemType::video                   # 视频内存 surface
-gpucopy::on                      # GPU 拷贝开启
-cqp -qpi 36 -qpp 38 -qpb 48      # CQP 固定 QP
-gop_size 300 -dist 4             # GOP300 + B帧距离4
-AdaptiveI:on                     # 自适应 I 帧
-extmbqp                          # 启用 MBQP
```

**可配置环境变量：** `QPI QPP QPB GOP_SIZE DIST DEVICE ROUTE_COUNT` 等。

---

### `run_45_from_manifest.sh` — 按内容精细化选 QP（最精确）

这是**最正式**的验证脚本。它不是看时间戳，而是真的去分析视频内容。它读取一个 CSV 清单（manifest.csv），里面记录了每个视频的"亮度"和"边缘密度"。

根据这两个值，它自己决定这个视频用哪个 QP 组合：

```python
def pick_profile(cid):
    if 95 <= mean_y <= 108 and 0.15 <= edge <= 0.225:
        return "day_guard_q34", 34, 36, 42   # 白天 Y 通道保护
    if 95 <= mean_y <= 112 and edge > 0.25:
        return "risk_q35", 35, 37, 43         # 高复杂度风险
    return "base_q36b48", 36, 38, 48          # 普通夜晚场景
```

相当于给每个视频**量身定制**压缩策略，是整个算法效果最核心的决策逻辑。

---

### `run_45_daynight_from_mp4_dir.sh` — 按时间戳区分白天夜晚

这个是按时间分策略的。它从文件名里提取出拍摄时间，判断是白天还是夜晚：

```bash
白天 06:00-18:59 → QPI/QPP/QPB 36/38/44   (保护质量)
夜晚 19:00-05:59 → QPI/QPP/QPB 47/49/51   (激进压缩)
```

因为白天视频纹理清晰细节多，需要保护；夜晚视频本来就模糊，可以压得更狠。这个方案比内容分析简单，但效果也不错。

---

### `run_single_mp4.sh` — 单文件快速测试

就是一个**最小化 demo**，你想验证某一路的效果，或者调参数，不用准备 45 个文件，直接喂一个 MP4，它输出一个压缩后的 MP4。相当于用最少的资源跑通整个流程。

---

## 脚本关系总览

```
一键入口（手里有 MP4）
run_45_from_mp4_dir.sh
    → ffmpeg demux → H.264
    → run_45_from_h264_dir.sh → oneVPL 45路
    → ffmpeg mux → HEVC MP4
            ↓ 直接给 .h264
直接跑 H.264 文件
run_45_from_h264_dir.sh
    → 生成 .par → oneVPL 45路
            ↓ 有 manifest.csv + risk.csv
最精确验证（按内容选 QP）
run_45_from_manifest.sh
    → Python 解析内容特征
    → 按 mean_y/edge_density 选 QP profile
            ↓ 有文件名时间戳
按时间分策略
run_45_daynight_from_mp4_dir.sh
    → 解析 HHMMSS → 白天/夜晚
            ↓ 单文件
最小验证
run_single_mp4.sh

每个脚本内部都 source b570_policy_env.sh → 设置 HybridTSRQ 算法参数
```
