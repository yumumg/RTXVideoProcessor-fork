# RTXVideoProcessor-fork 视频流性能与画质审计报告及修复清单

> 审计日期：2026-12-13  
> 修复状态：**已全部修复落地**（待 CI 编译与实机验证）  
> 审计范围：Demux → NVDEC/CPU 解码 → CUDA 色彩/位深转换 → RTX VSR/TrueHDR → 帧池/NVENC 编码 → Muxer 封装全链路

---

## 一、性能损失清单（吞吐、并行度、显存）

### [x] P0-PERF-1：CUDA Stream 初始化顺序错误 + 跨流数据竞态 + 每帧 3~4 次 CPU 阻塞同步
- **原位置**：`src/rtx_processor.cpp:598-615`, `src/rtx_processor.cpp` 各 `processGpu*`, `src/frame_pool.h:75`, `src/main.cpp:128,824,880,920`
- **根因**：
  1. `initializeWithContext` 先调 `createRTX()`（传入 `m_stream = nullptr`，即默认流 0），后调 `cudaStreamCreateWithFlags(&m_stream, cudaStreamNonBlocking)`；且所有 `cuMemcpy2D` 运行在流 0，而转换 kernel 运行在非阻塞 `m_stream`，二者无同步屏障，存在隐性数据竞态。
  2. 每帧触发 `CudaFramePool::acquire()` 的 `cudaStreamSynchronize(0)` + `processGpu*` 内部同步 + `main.cpp` 的 `rtx.syncStream()`，共 3~4 次 host 阻塞同步，导致 NVDEC / CUDA-RTX / NVENC 完全串行化。
- **已实施修复**：
  - `src/rtx_processor.cpp`：先 `cudaStreamCreate(&m_stream)`（异步不阻塞 CPU，同时对 stream 0 具备安全兜底同步语义）+ 创建 `m_inEvent`/`m_outEvent`（`cudaEventDisableTiming`），再调用 `createRTX()`；
  - 传入 FFmpeg `AVCUDADeviceContext->stream`（`m_externalStream`），在 `processGpuFrame()` 头尾通过 `cudaEventRecord` + `cudaStreamWaitEvent` 做 **GPU 端零 CPU 阻塞交接**；
  - 彻底移除每帧 `cudaStreamSynchronize`（仅在 CPU 回拷 `process()`、EOF flush 前和销毁时同步）。

### [x] P0-PERF-2：每帧多出 2~3 次全分辨率显存中转拷贝与显存浪费
- **原位置**：`src/rtx_processor.h:154-166`, `src/rtx_processor.cpp`
- **根因**：
  1. 每帧经由 `m_devBGRA` -> `cuMemcpy2D` -> `m_srcArray` -> RTX -> `m_dstArray` -> `cuMemcpy2D` -> `m_devABGR10` -> 编码帧，多出两次全分辨率 D2D 拷贝，8K 下多占 ~170 MB 显存。
  2. P010 SDR 路径还额外经由 `m_devTempY/UV` 中转（三轮读写）。
  3. Bypass 模式（`--no-vsr --no-thdr`）强制走 `YUV -> RGB -> YUV`，既费带宽又有损。
- **已实施修复**：
  - `src/rtx_processor.cpp` & `src/cuda_kernels.cu`：`m_srcArray`/`m_dstArray` 改用 `cuArray3DCreate`（`Depth=0`）+ `CUDA_ARRAY3D_SURFACE_LDST`；
  - 输入 kernel 用 `surf2Dwrite` 直接写入 `m_srcSurf`；输出 kernel 给 `m_dstArray` 绑定 `CUtexObject` 用硬件 `tex2D<float4>` 直接读取（同时透明支持 8-bit `RGBA8` 与 10-bit `UNORM_INT_101010_2`）；
  - 删除 `m_devBGRA`、`m_devABGR10`、`m_devTempY`、`m_devTempUV` 四个中间显存缓冲及所有 `cuMemcpy2D` D2D 拷贝；
  - Bypass 模式色彩/范围匹配时直接走 `cudaMemcpy2DAsync` 或无损 `launch_nv12_to_p010` / 抖动 `launch_p010_to_nv12`；仅在需要色域/范围转换时才走 `m_srcSurf` -> `m_srcTexPoint` 零拷贝转换；
  - 纯 Bypass 模式跳过加载 NGX (`createRTX`)。

### [x] P1-PERF-3：`CudaFramePool` 假池化额外锁死 7 帧显存
- **原位置**：`src/frame_pool.h:42-86`, `src/main.cpp:128`
- **根因**：每次 `acquire()` 均 `av_frame_unref` + `av_hwframe_get_buffer`，但 `m_frames` 强持有前 7 帧引用（8K P010 白占 ~700 MB）且每帧调 `cudaStreamSynchronize(0)`。
- **已实施修复**：
  - `src/frame_pool.h`：简化为单 `AVFrame` 轻量包装器，移除每帧 `cudaStreamSynchronize` 与 8 帧强引用数组；
  - `src/processor.h` & `src/main.cpp`：新增 `IProcessor::releaseFrame()`，`encode_and_write` 后立刻 `av_frame_unref` 释放包装器引用，由 FFmpeg `AVBufferPool` 引用计数精准回收显存。

### [x] P1-PERF-4：CUDA Kernel 写竞争与非向量化访存
- **原位置**：`src/cuda_kernels.cu`
- **根因**：`k_p010_to_nv12` 漏判 `(y % 2 == 0)` 导致双倍 UV 读写竞争；多个 kernel 按单字节访存。
- **已实施修复**：
  - `src/cuda_kernels.cu`：`k_p010_to_nv12` 和 `k_nv12_to_p010` 均严格判断 `(x & 1) == 0 && (y & 1) == 0`；
  - 全面采用 `uchar2`、`ushort2`、`uchar4` 向量化读写与 `size_t` 偏移计算。

### [x] P1-PERF-5：CFR 丢帧在 GPU 推理之后 + HDR 二次打开输入 + 兼容模式强制 Debug 日志 + CPU 路径分页内存
- **原位置**：`src/main.cpp`, `src/input_config.cpp`, `src/ffmpeg_utils.cpp`, `src/config_parser.cpp`, `src/rtx_processor.cpp`
- **已实施修复**：
  - `src/main.cpp`：将 `ts_manager.cfrSync()` 与 `shouldDropFrameForOutputSeek()` 移至 `processor->process()` 和 `av_hwframe_transfer_data()` 之前，丢弃帧零 GPU/传输开销；
  - `src/input_config.cpp` & `src/ffmpeg_utils.cpp`：删除 HDR 二次 `open_input` 和手动未对齐 `vdec->hw_frames_ctx`，改为 `in.vdec->extra_hw_frames = 4` 由 FFmpeg NVDEC 自动协商对齐的 P010/NV12；
  - `src/config_parser.cpp`：移除兼容模式硬编码 `cfg->debug = true`，支持 `-v`/`-loglevel`/`--verbose`/`--debug`/`-d`/`--cpu`；
  - `src/rtx_processor.cpp`：CPU/图像模式输出缓冲改用 `cudaMallocHost` 锁页内存 + 异步 `cuMemcpy2DAsync`；
  - `src/main.cpp`：移除未使用的 `sws_to_p010`/`bgra_frame`/`p010_frame` 死缓冲，并将 `audio_frame` 提到主循环外复用。

---

## 二、质量与正确性损失清单（色彩、位深、HDR、码控、完整性）

### [x] P0-QUAL-1：色彩转换链路系统性画质损失（色度锯齿、相位偏移、Full Range 裁切、缺 BT.601、矩阵与元数据错配）
- **原位置**：`src/cuda_kernels.cu`, `src/processor.h`, `src/rtx_processor.cpp`, `src/output_config.cpp`, `src/input_config.cpp`
- **已实施修复**：
  - 新增统一色彩配置模块 `src/color_utils.h`（`resolve_input_color_params` + `resolve_output_color_spec`），确保编码器 VUI/容器标签（含 `chroma_sample_location`）与 CUDA/SWS 转换矩阵/范围/色度位置 **100% 一致**；
  - `src/cuda_kernels.cu`：
    - 完整支持 **BT.601 / BT.709 / BT.2020** 三套精确系数与 **Full / Limited Range**；
    - YUV→RGB 全部升级为**带 Chroma Siting（LEFT / TOPLEFT / CENTER）的双线性色度上采样**，消除送入 VSR 前的 2×2 色度锯齿与 +0.5px 偏移；
    - RGB→YUV 升级为**带 Chroma Siting 的抗混叠色度下采样**（LEFT 3×2 `[1,2,1]/4`，TOPLEFT 3×3 `[1,2,1]/4 × [1,2,1]/4`，CENTER 2×2），8-bit 输出加 4×4 纯 ALU 有序 Bayer 抖动消除色带；
  - `src/processor.h`：按 decoded `AVFrame` 逐帧动态解析色彩属性（优先帧 VUI，回退 `codecpar` 及 SD→BT.601 / HDR→BT.2020 规范默认）；
  - `src/input_config.cpp`：补充通过流级 MDM/CLL/DOVI side data 识别无 `color_trc` 标签的 HDR 输入，并对 Dolby Vision Profile 5 打印明确警告。

### [x] P0-QUAL-2：HDR 静态元数据 `max_luminance` 算错 10 倍 + 缺失 HEVC 码流级 SEI
- **原位置**：`src/ffmpeg_utils.cpp:797`, `src/ffmpeg_utils.cpp:894-945`, `src/output_config.cpp`
- **已实施修复**：
  - `src/ffmpeg_utils.cpp`：`mdm->max_luminance = av_make_q(max_luminance, 1);`（1000 nits 不再错写成 100 nits）；
  - `copy_frame_hdr_side_data` 支持回退读取 `out.vstream->codecpar` 的静态 MDM/CLL 并附加到编码帧 side data，供现代 FFmpeg / NVENC SDK 写入 HEVC 码流级 SEI。

### [x] P0-QUAL-3：NVENC `maxrate`/`bufsize`/`keyint_min` 静默失效 + 默认码控次优 + 智能码率缺陷
- **原位置**：`src/output_config.cpp`, `src/config_parser.h`, `src/config_parser.cpp`
- **已实施修复**：
  - `src/output_config.cpp`：改写 `AVCodecContext` 真实字段 `out.venc->rc_max_rate`、`out.venc->rc_buffer_size`（安全限幅 `INT_MAX`）、`out.venc->keyint_min`，不再无效调用 `priv_data`；
  - 默认码控由平推 `constqp` 升级为 **VBR CQ (`cq`, 等价 `-rc vbr -cq <qp> -b:v 0`)**，并在所有非 `constqp` 模式下启用 `spatial-aq=1`（`aq-strength=8`）、`temporal-aq=1`、`multipass=qres`、`b_ref_mode=middle`（当 `bframes>=2`）以及自适应 `rc-lookahead`（<=4K 用 20，>4K 用 8）和充足的 `initial_pool_size`；显式 `--nvenc-rc constqp` 时不再传入冲突参数；仅在 `hevc_nvenc` 上设 NVENC 私有选项；
  - `calculate_smart_bitrate` 优先使用视频流自身码率并按 `scaleFactor^1.5` 连续缩放；`targetBitrateMultiplier` 改为 `double`；Simple 模式与兼容模式补齐 `--nvenc-qp`/`-qp`/`--nvenc-cq`/`-cq`/`--nvenc-bitrate-multiplier` 及 `--scale` 合法性校验。

### [x] P0-QUAL-4：视频与音频末尾丢帧（EOF 未 Flush 解码器）
- **原位置**：`src/main.cpp`
- **已实施修复**：
  - 抽取统一的 `handle_decoded_video_frame` 与 `handle_decoded_audio_frame`，在 Demuxer EOF 后对 `in.vdec` 和所有活跃 `in.audio_decoders` 发送 `nullptr` 排空 B 帧与硬件解码缓冲，然后再同步 GPU 流并 flush 编码器；
  - 补充 `avcodec_send_packet` 返回 `AVERROR(EAGAIN)` 时的安全排空处理；
  - 修正 `ensure_dts_monotonicity` 避免 `AV_NOPTS_VALUE` 覆盖 `last_dts`。

### [x] P1-QUAL-5：10-bit SDR 被无舍入截断降级为 8-bit
- **原位置**：`src/processor.h`, `src/rtx_processor.cpp`, `src/cuda_kernels.cu`, `src/output_config.cpp`, `src/input_config.cpp`
- **已实施修复**：
  - 检测 `inputIs10Bit`；当 `--no-thdr` 且输入为 10-bit SDR 时全程保持 **10-bit 管线**（10-bit `m_srcArray`/`m_dstArray` + `P010LE` + HEVC `main10`）；
  - 10-bit SDR 开启 THDR 时通过单遍 `launch_p010_to_rgba8_surf` 直接在浮点 RGB 转换后用 4×4 Bayer 抖动量化到 8-bit `m_srcSurf`；
  - `k_p010_to_nv12` 改为 4×4 Bayer 抖动舍入，消除 -0.5 LSB 偏暗和色带。

### [x] P1-QUAL-6：`--cpu` 路径反色/HDR花屏/props丢失/侧数据泄漏 & GPU 路径 8-bit HDR / 非常规格式花屏
- **原位置**：`src/processor.h`, `src/rtx_processor.cpp`, `src/main.cpp`, `src/ffmpeg_utils.cpp`
- **已实施修复**：
  - `src/processor.h`：`CpuProcessor` SDR 输出由 `AV_PIX_FMT_BGRA` 修正为 `AV_PIX_FMT_RGBA`（修复红蓝反转）；10-bit 输入自动切换 `AV_PIX_FMT_X2BGR10LE`；支持 BT.601/709/2020 与 `SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INT`；
  - `src/main.cpp`：`--cpu` 路径执行 `av_hwframe_transfer_data` 后补调 `av_frame_copy_props`，修复时间戳/色彩/side data 丢失；
  - `src/ffmpeg_utils.cpp`：`copy_frame_hdr_side_data` 先清理目标帧旧 HDR side data，根除 `CpuProcessor::m_out` 每帧内存泄漏；
  - `src/rtx_processor.cpp`：统一 `processGpuFrame()` 动态匹配 `(inSwFmt, m_srcIs10Bit, outSwFmt)`，新增 `launch_nv12_to_rgb10_surf` 修复 8-bit HDR 花屏，对 4:4:4 / 12-bit 等非 NV12/P010 硬件格式明确报错提示使用 `--cpu`。

### [x] P2-QUAL-7：几何元数据（SAR / Display Matrix）未透传 & VSR 自动禁用阈值修复
- **原位置**：`src/output_config.cpp`, `src/ffmpeg_utils.cpp`, `src/input_config.cpp`
- **已实施修复**：
  - `src/output_config.cpp` & `src/ffmpeg_utils.cpp`：透传 `sample_aspect_ratio`（至 `venc`、`vstream` 及 `codecpar`）和 `AV_PKT_DATA_DISPLAYMATRIX`（保留手机竖屏/旋转角度）；
  - `src/input_config.cpp`：`--scale <= 1.05`（如 1× AI 修复）不再因高分辨率自动禁用 VSR；超分场景下精确校验 `>4K` 或目标超 8K 硬件上限并输出准确日志；
  - `src/processor.h`：检测到隔行帧（`AV_FRAME_FLAG_INTERLACED`）时打印明确 `LOG_WARN`。

---

## 三、待验证事项（CI / 实机）
- 当前本地无 CUDA Toolkit / MSVC / RTX Video SDK，需通过 GitHub Actions CI（`windows-2022` + VS 2022 + CUDA 12.8.1 + vcpkg FFmpeg）完成编译验证；
- 建议实机回归测试用例：
  1. 8-bit BT.709 1080p SDR（默认 VSR+THDR 及 `--no-thdr`）→ 检查帧数完整（含末尾帧）、HDR `mdcv` 显示 `1000 cd/m²`、吞吐 FPS 与显存占用；
  2. 480p BT.601 SD 视频 & OBS Full Range 录屏 → 检查肤色/黑位/高光无偏色与裁切、红字边缘无 2×2 锯齿；
  3. 10-bit HDR10（含无容器 `color_space` 源）& 10-bit Main10 SDR（`--no-thdr`）→ 检查全程 10-bit `main10` 与色彩准确；
  4. `-b:v 10M -maxrate 15M` 兼容模式 → 检查 `ffprobe`/码率分布确认峰值限流生效；
  5. `--cpu --no-thdr` 与 `--cpu` HDR → 检查 R/B 通道正常、无花屏；
  6. 手机竖屏视频（含 Display Matrix）& 1440×1080 非 1:1 SAR 视频 → 检查方向与宽高比保留。
