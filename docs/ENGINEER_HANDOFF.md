# MFX50 B570 SDK 工程交付总说明

版本：`1.0.0-b570-complete`

本文是给软件工程师的第一入口。工程师拿到包后，应先读本文，再按需要查看 `POLICY_SDK_API.md`、`B570_POLICY_MAPPING.md` 和 `B570_VIDEO_COMPRESSION_FLOW.md`。

## 1. 交付边界

这个包交付的是二进制 SDK 和 B570 可运行 example，不交付算法源码。

包内包含：

- 公开头文件：`include/`
- 动态库：`lib/`
- 可执行 demo 和 B570 运行示例：`bin/`
- B570 运行脚本：`examples/b570_fastpath/`
- 文档：`docs/`

包内不包含：

- 算法源码
- 调参探针
- SSIM/评估脚本
- 测试视频
- 临时输出目录

## 2. 推荐使用方式

工程上分两种接入：

| 场景 | 推荐入口 | 说明 |
| --- | --- | --- |
| 单 B570 多路实时/离线压缩验证 | `examples/b570_fastpath/*.sh` | 默认 45 路，也可以指定路数 |
| 工程师自建流水线/其他硬件 | `libmfx50_policy.so` | 只调用算法决策层，再映射到自己的编码器 |
| SDK C API 预研 | `mfx50_realtime.h` | 保留接口，当前不作为 45 路验证主路径 |

当前已经验证无封装衰减的是 B570 运行示例：

```text
sample_multi_transcode_b570
examples/b570_fastpath/run_45_from_manifest.sh
examples/b570_fastpath/run_45_from_h264_dir.sh
```

## 3. 快速运行

### 3.1 运行 H.264 AnnexB 多路压缩

默认运行 45 路，用于复现 B570 验证。输入目录需要至少有对应数量的 `.h264` 或 `.264` 文件。

```bash
tar -xzf mfx50rt-b570-sdk-1.0.0-b570-complete-linux-x86_64.tar.gz
cd mfx50rt-b570-sdk-1.0.0-b570-complete-linux-x86_64

export DEVICE=/dev/dri/renderD129
examples/b570_fastpath/run_45_from_h264_dir.sh /path/to/h264_45 /tmp/mfx50_b570_45
```

指定路数：

```bash
export DEVICE=/dev/dri/renderD129
ROUTE_COUNT=16 examples/b570_fastpath/run_45_from_h264_dir.sh /path/to/h264_16 /tmp/mfx50_b570_16
```

输出：

```text
/tmp/mfx50_b570_45/
  b570_<路数>_routes.par
  h265/ch000.h265 ...
  logs/transcode.log
```

### 3.2 运行 MP4 多路离线压缩

默认运行 45 路。输入目录需要至少有对应数量的 H.264 MP4 文件。

```bash
export DEVICE=/dev/dri/renderD129
examples/b570_fastpath/run_45_from_mp4_dir.sh /path/to/mp4_45 /tmp/mfx50_b570_mp4_45
```

指定路数：

```bash
export DEVICE=/dev/dri/renderD129
ROUTE_COUNT=16 examples/b570_fastpath/run_45_from_mp4_dir.sh /path/to/mp4_16 /tmp/mfx50_b570_mp4_16
```

输出：

```text
/tmp/mfx50_b570_mp4_45/
  h264/      # 从 MP4 demux 出来的临时 AnnexB
  h265/      # HEVC elementary stream
  mp4/       # 重新 mux 后的 HEVC MP4
  logs/
```

### 3.3 运行单个 MP4

```bash
export DEVICE=/dev/dri/renderD129
examples/b570_fastpath/run_single_mp4.sh input.mp4 output.mp4
```

这个接口用于离线视频压缩验证，不代表 45 路调度压力。

### 3.4 复跑 manifest 回归

`manifest.csv` 至少需要包含：

```text
id,input_codec,input_annexb
```

如果提供 `RISK_CSV`，脚本会按历史 B570 v3 规则选择三档 profile。

```bash
export DEVICE=/dev/dri/renderD129
export RISK_CSV=/path/to/risk.csv
examples/b570_fastpath/run_45_from_manifest.sh /path/to/manifest.csv /tmp/mfx50_manifest_batch0 0 45
```

参数含义：

| 参数 | 含义 |
| --- | --- |
| `manifest.csv` | 输入清单 |
| `output_dir` | 输出目录 |
| `route_offset` | 从 manifest 第几路开始，默认 `0` |
| `route_count` | 本次运行路数，默认 `45` |

说明：脚本名里保留 `45` 是因为它最早用于 45 路 B570 验证；当前版本已经支持通过 `ROUTE_COUNT` 或 manifest 的 `route_count` 指定实际运行路数。

## 4. B570 运行示例环境参数

脚本会自动 source `examples/b570_fastpath/b570_policy_env.sh`。默认参数如下：

| 变量 | 默认值 | 含义 |
| --- | ---: | --- |
| `DEVICE` | `/dev/dri/renderD129` | B570 render node |
| `QPI` | `36` | I 帧基础 QP |
| `QPP` | `38` | P 帧基础 QP |
| `QPB` | `48` | B 帧基础 QP |
| `GOP_SIZE` | `300` | 最大 GOP |
| `DIST` | `4` | B 帧参考距离，启用 IPB |
| `USAGE` | `veryfast` | oneVPL 编码速度档 |
| `OUTPUT_FPS` | `30` | MP4 mux 输出帧率 |
| `MFX50RT_SAMPLE_HYBRIDTSRQ` | `1` | 启用交通监控 ROI/策略逻辑 |
| `MFX50RT_SAMPLE_HYBRIDTSRQ_ROI_ONLY` | `1` | 只输出小面积 ROI，不做全帧 MBQP |
| `MFX50RT_SAMPLE_HYBRIDTSRQ_DISABLE_FRAME_QP` | `1` | 禁用逐帧大幅全局 QP 跳动 |
| `MFX50RT_SAMPLE_ROI_ANALYZE_INTERVAL` | `30` | ROI 分析间隔 |
| `MFX50RT_SAMPLE_MBQP_REUSE_INTERVAL` | `30` | ROI/MBQP 结果复用间隔 |
| `MFX50RT_SAMPLE_ROI_DELTA_QP` | `-4` | 车辆/运动区域保护强度 |
| `MFX50RT_SAMPLE_PLATE_ROI_DELTA_QP` | `-12` | 疑似车牌保护强度 |
| `MFX50RT_SAMPLE_PLATE_ROI_MARGIN` | `24` | 车牌 ROI 外扩像素 |
| `MFX50RT_SAMPLE_MBQP_SAFE_MAX` | `38` | ROI 安全 QP 上限 |

QP 越大，压缩越强，画质越低。`delta_qp < 0` 表示保护区域，`delta_qp > 0` 表示背景更强压缩。

## 5. 包内各库用途

| 文件 | 用途 | 工程建议 |
| --- | --- | --- |
| `lib/libmfx50_policy.so` | 跨设备算法 policy 库，输出 QP/GOP/ROI/IDR/去噪/复用决策 | 自建流水线时首选调用 |
| `lib/libmfx50_realtime.so` | 实时 C API 原型库 | 保留接口，当前不是 45 路验证主路径 |
| `lib/libmfx50rt.so` | 底层运行时/内部 demo 支持库 | 主要供包内 demo 使用 |
| `lib/libmfx50_encoder.so` | 编码器封装实验库 | 主要供包内 demo 使用 |
| `bin/sample_multi_transcode_b570` | B570 oneVPL 多路硬解硬编快路径 | 当前 45 路验证主程序 |
| `bin/policy_decision_demo` | policy C ABI 接口演示程序 | 演示算法决策输出，不处理视频 |
| `bin/query_capabilities` | 能力查询 demo | 集成排查时使用 |

## 6. `libmfx50_policy.so` 调用模型

Policy 库不直接处理视频码流，也不管理 GPU。它只回答：

```text
当前帧/当前路应该用什么 QP、GOP、ROI、IDR、背景 QP、去噪和帧复用策略。
```

推荐调用顺序：

```c
MFX50_PolicyConfig pcfg = {0};
pcfg.struct_size = sizeof(pcfg);
pcfg.api_version = MFX50_POLICY_API_VERSION;
pcfg.mode = MFX50_MODE_TARGET_90;
pcfg.target_streams = 45;
pcfg.input_fps = 30.0f;
pcfg.target_encode_fps = 30.0f;

MFX50_PolicyContext* ctx = NULL;
mfx50_policy_create(&pcfg, &ctx);

MFX50_StreamConfig scfg = {0};
scfg.struct_size = sizeof(scfg);
scfg.stream_id = 0;
scfg.width = 1920;
scfg.height = 1080;
scfg.fps = 30.0f;
scfg.input_codec = MFX50_CODEC_H264;
scfg.pixel_format = MFX50_PIXFMT_NV12;
scfg.is_realtime = 1;

MFX50_PolicyStream* stream = NULL;
mfx50_policy_create_stream(ctx, &scfg, &stream);

MFX50_FrameFeatures feat = {0};
feat.struct_size = sizeof(feat);
feat.frame_index = frame_index;
feat.pts = pts;
feat.mean_y = mean_y;
feat.edge_density = edge_density;
feat.motion_score = motion_score;
mfx50_policy_submit_features(stream, &feat);

MFX50_EncodeDecision decision = {0};
decision.struct_size = sizeof(decision);
mfx50_policy_get_decision(stream, &decision);
```

每路摄像头应有独立的 `MFX50_PolicyStream`。多卡、多 oneVPL session、RTSP、MP4、surface 生命周期由工程侧负责。

## 7. Policy 关键结构

### `MFX50_PolicyConfig`

| 字段 | 含义 |
| --- | --- |
| `struct_size` | 必须填 `sizeof(MFX50_PolicyConfig)` |
| `api_version` | 必须填 `MFX50_POLICY_API_VERSION` |
| `mode` | 策略模式：质量优先、85% 压缩、90% 目标、自定义 |
| `target_streams` | 目标并发路数，例如 `45` |
| `input_fps` | 输入帧率 |
| `target_encode_fps` | 目标编码帧率 |
| `max_latency_frames` | 可接受延迟帧数 |
| `encoder_caps` | 编码器能力，影响 ROI/GOP/IDR 降级 |
| `policy_file` | 可选策略文件路径，第一版可为空 |

### `MFX50_EncoderCaps`

工程师应按具体编码器能力填写。

| 字段 | 含义 |
| --- | --- |
| `supports_b_frames` | 是否支持 B 帧 |
| `supports_roi` | 是否支持 ROI |
| `supports_mbqp` | 是否支持块级 QP/MBQP |
| `supports_dynamic_gop` | 是否支持动态 GOP |
| `supports_idr_request` | 是否支持请求 IDR |
| `supports_negative_delta_qp` | 是否支持 ROI 降 QP |
| `supports_positive_delta_qp` | 是否支持背景升 QP |
| `max_roi_count` | 单帧最多 ROI 数 |
| `roi_alignment` | ROI 对齐粒度，如 16/32 |
| `min_qp/max_qp` | 编码器 QP 范围 |
| `min_delta_qp/max_delta_qp` | ROI delta QP 范围 |
| `max_b_frame_dist` | 最大 B 帧距离 |
| `max_gop_size` | 最大 GOP |

### `MFX50_StreamConfig`

| 字段 | 含义 |
| --- | --- |
| `stream_id` | 路号，建议从 0 开始 |
| `width/height` | 视频分辨率 |
| `fps` | 该路帧率 |
| `input_codec` | `MFX50_CODEC_H264/H265/RAW` |
| `pixel_format` | `NV12/YUV420/GRAY` |
| `is_realtime` | `1` 实时流，`0` 离线视频 |

### `MFX50_FrameFeatures`

这是 policy 主输入，工程侧可以从低分辨率抽样帧、硬解 surface 或外部分析模块得到。

| 字段 | 含义 |
| --- | --- |
| `frame_index` | 帧序号 |
| `pts` | 时间戳 |
| `mean_y` | Y 通道平均亮度 |
| `edge_density` | 边缘密度 |
| `motion_score` | 运动强度 |
| `dark_ratio` | 暗部比例 |
| `overexposed_ratio` | 过曝比例 |
| `road_y_variance` | 道路区域亮度方差 |
| `scene_cut_score` | 场景切换强度 |
| `recent_bitrate` | 最近码率 |
| `recent_compression_percent` | 最近压缩率 |
| `recent_encode_fps` | 最近编码 fps |
| `recent_latency_ms` | 最近延迟 |
| `recent_drop_frames` | 最近丢帧数 |

### `MFX50_Metadata`

外部目标检测、车牌检测、文字/标牌检测可以通过 metadata 输入。

| 字段 | 含义 |
| --- | --- |
| `object_count` | 有效目标数，最多 `MFX50_MAX_METADATA_OBJECTS` |
| `type` | `VEHICLE/PLATE/SIGN/TEXT/ROAD/BACKGROUND` |
| `x/y/w/h` | 像素坐标 |
| `confidence` | 置信度 |
| `track_id` | 跨帧跟踪 ID，没有可填 `-1` |
| `timestamp` | 目标时间戳 |
| `priority` | 外部优先级 |
| `suggested_delta_qp` | 外部建议 delta QP，policy 会融合而不是盲信 |

### `MFX50_EncodeDecision`

| 字段 | 含义 |
| --- | --- |
| `decision_id` | 决策递增 ID |
| `profile_id` | 当前 profile，如 `base_q36b48/day_guard_q34/risk_q35` |
| `qpi/qpp/qpb` | I/P/B 帧 QP |
| `gop_size` | 建议 GOP |
| `b_frame_dist` | B 帧距离 |
| `request_idr` | 是否请求 IDR |
| `reuse_previous_frame` | 是否建议静态帧复用 |
| `background_delta_qp` | 背景区正 delta QP |
| `denoise_strength` | 背景轻去噪强度 |
| `applied_flags` | 本次启用的策略 |
| `disabled_flags` | 因编码器能力不足被关闭的策略 |
| `reason` | 决策/降级说明 |
| `roi_count` | ROI 数量 |
| `rois[]` | ROI 列表 |

## 8. 算法压缩流程

```text
实时摄像头或离线 MP4
  -> 输入 H.264/H.265 packet
  -> B570 oneVPL 硬解
  -> video-memory surface
  -> 低频/低成本场景特征
       mean_y, edge_density, motion_score, dark_ratio, overexposed_ratio
  -> 交通监控 ROI policy
       车辆/运动目标中等保护
       车牌/车头车尾强保护
       标牌/文字小面积保护
       树叶/天空/路面纹理默认不保护
  -> CQP profile 选择
       base_q36b48
       day_guard_q34
       risk_q35
  -> B 帧 + 长 GOP + AdaptiveI
  -> ROI delta QP 写入 oneVPL
  -> B570 HEVC 硬编
  -> H.265 elementary stream
  -> 工程侧 mux 成 MP4/TS/FLV 或继续推流
```

关键原则：

- 主压缩收益来自 CQP profile、B 帧、长 GOP 和硬件异步流水线。
- ROI 只保护交通监控价值区域，避免把树叶、天空、路面纹理误当重要区域。
- 不做每帧全分辨率 CPU MBQP，避免破坏 45 路实时。
- Y 通道相对保守，U/V 可以更激进，但不能低于通道 SSIM 底线。

## 9. 已验证结论

封装后的完整 B570 SDK example 已复跑 45 路 10 分钟批次：

| 项目 | 结果 |
| --- | ---: |
| 路数 | 45 |
| 运行状态 | PASS |
| 单路编码 fps | 约 32.42 |
| 封装前压缩率 | 80.135879% |
| 封装后压缩率 | 80.135882% |
| 输出总大小差异 | -0.000011% |
| 已完整比较 SSIM 样本 | 17 路 |
| 已比较样本 SSIM 差异 | 0 |

因此，封装动作没有引入可见的性能或质量衰减。完整 122 视频历史基线见 `B570_BINARY_SDK_README.md`。


