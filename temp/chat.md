### USER
````markdown
# Conversation
- conversationId: f1e988af-813c-4c16-ae8d-e7bd83cae808
- endpoint: luciferai
- title: 英伟达视频超分
- exportAt: 16:10:42 GMT+0800 (香港标准时间)

## History
**User**
有办法利用英伟达的这个给视频超分吗


**GPT-5.6**
我先确认一下这个选项目前支持哪些播放器、浏览器和显卡驱动。截图里的功能更偏向“播放时实时超分”，和导出一份真正高分辨率的视频不是一回事。可以。截图里的是 **RTX Video Super Resolution（RTX 视频超分辨率，VSR）**，它会利用 RTX 显卡的 Tensor Core，在播放视频时实时去除压缩块、锐化细节，并把低分辨率画面放大到当前显示尺寸。支持全部消费级 GeForce RTX 显卡，包括 RTX 20/30/40/50 系列，系统要求为 64 位 Windows 10/11。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))

不过需要区分两种用途：

### 1. 只想播放时看起来更清晰

你截图里的选项就能做到，但它是**实时显示增强**，不会改变原视频文件，也不会生成超分后的新视频。

建议这样测试：

1. 保持“Super Resolution”勾选，质量选择“自动”。
2. 更新 NVIDIA 驱动和 NVIDIA App。
3. 使用最新版 Chrome、Edge、Firefox，或者支持 RTX Video 的 VLC。
4. 确认播放器或浏览器开启了硬件加速。
5. 播放一个 360p～1440p 的视频，例如在 2K/4K显示器上播放 720p 视频并全屏。
6. 播放后回到这里观察，状态应该从“非活动”变成“活动”。

RTX Video 支持 Chrome、Edge、Firefox 和 VLC；浏览器中的多数 360p～1440p 视频可以处理，但部分 DRM 视频和 YouTube Shorts 可能不支持。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))

截图中的“状态：非活动”**不表示功能损坏**，通常只是当前没有符合条件且正在显示的视频。视频被最小化、遮挡，或者不需要放大时，功能可能不会激活。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))

“未检测到 HDR10 显示器”只影响下面的 **RTX Video HDR**，不影响普通的视频超分辨率。

### 常见无法激活的处理方法

- **笔记本电脑**：进入 Windows“设置 → 系统 → 显示 → 图形”，把 Chrome、Edge、Firefox 或 VLC 设置为“高性能”，确保使用 RTX 独显；接通电源后测试。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))
- **Edge**：关闭 Edge 设置里的“增强视频”，避免微软自己的视频增强功能与 NVIDIA VSR 冲突。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))
- **浏览器**：打开“使用硬件加速/图形加速”并重启浏览器。
- **测试素材**：用 4K 显示器播放 720p YouTube 视频，全屏最容易确认效果。
- **查看状态**：也可以在 NVIDIA App 的“系统 → 视频”页面开启状态指示器。([nvidia.com](https://www.nvidia.com/en-gb/geforce/news/nvidia-app-update-dlss-overrides-and-more/?utm_source=openai))

### 2. 想导出一份超分后的视频文件

这个控制面板选项本身**不能导出**。要永久生成 2K/4K 文件，需要使用集成 RTX Video 技术的视频软件，例如部分版本的 DaVinci Resolve、Wondershare Filmora，或者使用 NVIDIA RTX Video SDK 自己开发处理程序。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))

因此：

- **只是看片更清晰**：直接用截图里的功能。
- **要保存超分后的视频**：使用剪辑软件、专用视频超分软件或 RTX Video SDK。
- **不要期待真正恢复原始细节**：它主要是 AI 推断细节、锐化边缘和减少压缩痕迹，低清片源能明显变干净，但不会等同于原生 4K。


**User**
要保存超分后的视频
想要这个 有啥软件或者方法吗


**GPT-5.6**
我先按“能实际导出文件”筛选现成软件和免费方案，并确认哪些是真正调用 NVIDIA/RTX 加速，哪些只是播放器里的实时增强。之后我会给你一条最省事的操作路径。已经确认到一个关键点：现在不必录屏“抓”控制面板效果。DaVinci Resolve 的付费 Studio 版直接集成了 **NVIDIA RTX Video Super Resolution**，可以把处理结果正常编码导出；另外还有一个较新的免费 ComfyUI 节点方案。可以，而且如果你想要的就是截图里那套 **NVIDIA RTX Video Super Resolution**，目前最合适的是下面两个方案。

## 首选：DaVinci Resolve Studio

这是最省事、最稳定的方式。**DaVinci Resolve Studio 已经直接集成 NVIDIA RTX Video Super Resolution**，可以选择 2x/4x 超分，然后导出成新的 MP4/MKV/MOV 文件。注意必须是收费的 **Studio 版**，免费版通常没有完整的 Super Scale 功能。NVIDIA 也把 DaVinci Resolve 列为已经集成 RTX Video 的创作软件。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))

### 操作步骤

1. 安装 **DaVinci Resolve Studio 21**。
2. 把 NVIDIA 驱动更新为最新版，建议使用 **Studio Driver**。
3. 新建项目，导入原视频并拖到时间线。
4. 在“编辑”页面选中视频片段。
5. 打开右上角：
   `检查器 → 视频 → Super Scale`
   
   如果检查器里没找到，也可以：
   `媒体池右键视频 → 片段属性/Clip Attributes → Video → Super Scale`
6. 选择：
   - `2x NVIDIA RTX Video`
   - 或 `4x NVIDIA RTX Video`
7. 质量先选 `High`，显卡性能足够再用 `Ultra`。
8. 在项目设置中把时间线和输出分辨率设成目标分辨率。
9. 进入“交付”页面导出：
   - 格式：`MP4`
   - 编码器：`H.265`
   - 硬件编码器：`NVIDIA`
   - 帧率：保持和原视频一致
10. 加入渲染队列并开始渲染。

Resolve 的 Super Scale 是对源素材进行实际处理，不只是放大预览；RTX 版本提供 2x 和 4x，并可选择 Low、Medium、High、Ultra 等质量档。([forum.blackmagicdesign.com](https://forum.blackmagicdesign.com/viewtopic.php?f=21&start=0&t=202558&uid=16&utm_source=openai))

### 推荐组合

| 原视频 | 目标 | 设置 |
|---|---|---|
| 1080p | 4K | `2x NVIDIA RTX Video + High/Ultra` |
| 720p | 1440p | `2x NVIDIA RTX Video + High` |
| 720p | 4K | `4x NVIDIA RTX Video`，最终输出设为 4K |
| 480p | 1080p | 先试 `2x High`，压缩严重再试 `4x` 后缩到 1080p |

这里的 `High/Ultra` 表示使用更多 GPU 资源进行更高质量的处理，不是让你选择“原视频质量”。([nvidia.custhelp.com](https://nvidia.custhelp.com/app/answers/detail/a_id/5448/~/rtx-video-faq?utm_source=openai))

导出建议：

- 1080p：H.265，约 `15–25 Mbps`
- 4K：H.265，约 `45–80 Mbps`
- 追求兼容性：使用 H.264
- 追求质量且还要继续剪辑：使用 DNxHR HQ/HQX，但文件会非常大
- 不要顺便插帧到 60 FPS，除非确实需要，否则会明显增加处理时间

## 免费方案：ComfyUI RTX VSR 节点

2026 年已经有可直接调用 **RTX Video Super Resolution** 的 ComfyUI 节点。它是真正使用 RTX Video VSR，不是 Real-ESRGAN 冒充 NVIDIA VSR。NVIDIA 的视频生成指南也推荐使用这个节点进行视频超分。([blogs.nvidia.com](https://blogs.nvidia.com/blog/rtx-ai-garage-ces-2026-open-models-video-generation/?utm_source=openai))

### 大致流程

1. 安装最新版 ComfyUI。
2. 打开 ComfyUI Manager。
3. 搜索并安装：
   `Nvidia_RTX_Nodes_ComfyUI`
4. 从该节点项目中加载官方示例工作流：
   `rtx_video_upscale.json`
5. 在 `LoadVideo` 中选择视频。
6. 在 `RTX Video Super Resolution` 节点中设置：
   - 倍率：`2` 或 `4`
   - 质量：`HIGH` 或 `ULTRA`
7. 执行工作流。
8. `SaveVideo` 节点会生成处理后的视频。

这个官方示例工作流会提取视频帧、音频和原始 FPS，超分后再重新组合并保存，所以可以保留声音。([github.com](https://github.com/Comfy-Org/Nvidia_RTX_Nodes_ComfyUI))

缺点是安装比 Resolve 麻烦，而且官方示例会把视频拆成大量帧处理。长视频可能占用很多内存，建议先切成 5～10 分钟的小段，处理完成后再无损拼接。

## 质量优先：Topaz Video

如果原视频是：

- 老录像
- 低码率网盘视频
- 严重马赛克和压缩块
- 模糊的人脸
- VHS、DVD 或旧摄像机素材

通常 **Topaz Video** 的处理能力比 RTX VSR 更强，因为它有针对人脸、噪点、压缩损伤和动画的不同模型。不过它调用的是自己的 AI 模型，只是使用 NVIDIA GPU 加速，并不是截图中的 RTX Video 算法。当前产品名称是 **Topaz Video**；旧的 Topaz Video AI 已于 2025 年停止继续开发。([docs.topazlabs.com](https://docs.topazlabs.com/topaz-video/tvai-vs-tv?utm_source=openai))

简单配置：

- 普通真人视频：`Proteus Natural`
- 低清、压缩严重：`Proteus` 或 `Artemis Low/Medium Quality`
- 小尺寸人脸：`Iris`
- 动画：`Gaia 2`
- 输出：2x 或 4K
- 编码：H.265 Main10 或 H.265 Main

Topaz Video 支持直接导出 H.264、H.265、AV1、DNxHR 和无损图片序列；Windows 推荐 RTX 30 系列以上、8GB 或更多显存。([docs.topazlabs.com](https://docs.topazlabs.com/topaz-video/reference-guide/supported-file-formats-encoders-and-containers?utm_source=openai))

## 我的建议

- **要的就是截图中 NVIDIA 的效果**：用 `DaVinci Resolve Studio → 2x/4x NVIDIA RTX Video`
- **不想付费、愿意折腾**：用 `ComfyUI + Nvidia_RTX_Nodes_ComfyUI`
- **追求修复质量，不介意不是同一个算法**：用 `Topaz Video`
- **不要用 OBS 录屏保存播放效果**：会多一次编码损失，还可能抓不到 RTX VSR 处理后的正确画面

把你的**显卡型号、原视频分辨率/帧率，以及是真人视频还是动画**发出来，我可以直接给你匹配超分倍率、质量档和导出码率。


**User**
RTXVideoProcessor
这个项目呢 我一直没有成功 输出是绿屏


**GPT-5.6**
我先确认 `RTXVideoProcessor` 的具体实现、依赖和已知问题。绿屏通常发生在解码后的像素格式、NV12/P010 纹理处理、D3D 设备选择或编码器输入这几层，先定位项目实际走的是哪条管线。这个项目确实能把 RTX VSR 结果编码成文件，但它自己的 README 仍把项目标成 Beta，并说明主要只在 Windows 11 + RTX 4070 上测试。它默认同时开启 VSR 和 TrueHDR，所以先要分清是“超分处理链输出坏了”，还是播放器把默认的 10-bit HDR/P010 输出显示成了绿色。 citeturn2view0turn3view1这个项目**理论上正适合导出 RTX VSR 视频**，但绿屏未必是你的操作问题。它的 GPU 管线对输入像素格式处理得比较激进，而且默认还会同时开启 TrueHDR。

源码里有两个明显的风险点：

- 默认同时启用 `VSR + TrueHDR`，会输出 HEVC Main10、P010、BT.2020/PQ。播放器或硬件解码不兼容时，可能直接显示绿色。关闭 TrueHDR 后，项目会改为 8-bit NV12 和 HEVC Main。([raw.githubusercontent.com](https://raw.githubusercontent.com/DrC0ns0le/RTXVideoProcessor/main/src/output_config.cpp))
- GPU 路径只明确识别 `P010`；其他格式基本都按 `NV12` 处理。如果输入是 `yuv444p`、12-bit、某些 AV1/VP9、特殊 HEVC Profile，解码纹理可能被错误解释，完整绿屏就很符合这种情况。([raw.githubusercontent.com](https://raw.githubusercontent.com/DrC0ns0le/RTXVideoProcessor/main/src/processor.h))

**先这样处理**

你的需求只是超分，不需要 TrueHDR。先使用：

```bat
RTXVideoProcessor.exe -v -y -i input.mp4 --no-thdr --vsr-quality 4 output_vsr.mkv
```

先输出成 `MKV`，排除 MP4 封装兼容性问题。

不要先用这个默认命令：

```bat
RTXVideoProcessor.exe input.mp4 output.mp4
```

因为它会默认开启 TrueHDR。项目 README 也明确写了 VSR 和 TrueHDR 默认同时启用。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

**统一输入格式**

如果还是绿屏，先用正式 FFmpeg 把输入规范化成最普通的 H.264 8-bit 4:2:0：

```bat
ffmpeg -i input.mp4 ^
-map 0:v:0 -map 0:a? ^
-vf "scale=trunc(iw/2)*2:trunc(ih/2)*2,format=yuv420p" ^
-c:v libx264 -preset slow -crf 15 ^
-c:a copy normalized.mkv
```

再运行：

```bat
RTXVideoProcessor.exe -v -y -i normalized.mkv ^
--no-thdr --vsr-quality 4 output_vsr.mkv
```

这样可以排除以下问题：

- AV1、VP9 输入
- `yuv444p`
- 10/12-bit SDR
- 奇数宽高
- 特殊 H.264/HEVC Profile
- 不正常的色彩元数据

项目文档正式列出的输入重点也是 H.264/H.265，而不是任意 FFmpeg 支持的格式。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

**三步定位**

1. 测试不经过 RTX 算法的 CUDA 编解码：

```bat
RTXVideoProcessor.exe -v -y -i normalized.mkv ^
--no-vsr --no-thdr baseline.mkv
```

如果 `baseline.mkv` 也是绿色，问题不在 VSR，而在这个项目的 NVDEC、CUDA 色彩转换或 NVENC 管线。

2. 测试 CPU 色彩转换路径：

```bat
RTXVideoProcessor.exe -v --cpu -y -i normalized.mkv ^
--no-thdr --vsr-quality 4 output_cpu.mkv
```

项目的 `--cpu` 仍然会调用 RTX 处理，但会绕开主要的 GPU 零拷贝色彩转换路径。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

结果判断：

| 结果 | 原因 |
|---|---|
| GPU 绿屏，CPU 正常 | CUDA 零拷贝、NV12/P010 或纹理格式问题 |
| CPU 和 GPU 都绿屏 | RTX SDK DLL、输入格式、驱动或项目兼容问题 |
| 关闭 VSR 后也绿屏 | 不是 VSR 问题，是项目基础管线问题 |
| 只有默认命令绿屏 | 大概率是 TrueHDR/Main10 播放兼容问题 |

3. 判断是文件坏了还是播放器显示错误：

```bat
ffmpeg -hwaccel none -i output_vsr.mkv -frames:v 1 output_frame.png
```

- `output_frame.png` 正常：输出文件基本正常，是播放器或硬件 HEVC 解码问题。
- PNG 也是绿色：绿色已经被编码进文件，属于项目处理管线问题。

**检查输入**

执行：

```bat
ffprobe -v error -select_streams v:0 ^
-show_entries stream=codec_name,profile,width,height,pix_fmt,color_space,color_transfer,color_primaries ^
-of default=nw=1 input.mp4
```

比较稳妥的输入应该类似：

```text
codec_name=h264
profile=High
pix_fmt=yuv420p
color_space=bt709
color_transfer=bt709
color_primaries=bt709
```

如果出现以下格式，建议先规范化：

```text
av1
vp9
yuv444p
yuv444p10le
yuv420p12le
p016le
```

**还要检查两件事**

1. 使用发布页的 `v1.0.0`，不要用早期 `v0.1.0-alpha`。`v1.0.0` 的发布时间是 2025 年 12 月 28 日。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor/releases))
2. `nvngx_vsr.dll` 和 `nvngx_truehdr.dll` 必须从**同一个 NVIDIA RTX Video SDK 包**的这个目录复制：

```text
RTX_Video_SDK\bin\Windows\x64\rel\
```

两个 DLL 都放在 `RTXVideoProcessor.exe` 旁边，不要从系统目录、播放器或其他软件目录混着复制。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor/releases))

另外，项目自己的预编译版本运行要求写的是 **Windows 11、RTX 40 系或更新显卡、驱动 546.01+**。如果你是 RTX 20/30 系，即使浏览器里的 RTX VSR 可以正常工作，也不代表这个项目的预编译管线可靠支持。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

最关键的是把下面这些信息贴出来：

```text
显卡型号：
驱动版本：
RTXVideoProcessor 版本：
实际运行命令：
输入 ffprobe 结果：
output_vsr.mkv 的 ffprobe 结果：
-v 输出日志最后约 50 行：
```

尤其是显卡型号和 `pix_fmt`，基本可以判断绿屏发生在哪一层。


**User**
测试不经过 RTX 算法的 CUDA 编解码：
绿屏
测试 CPU 色彩转换路径：
绿
C:\Users\eason\Downloads\Video\rtxvideoprocessor>ffprobe -v error -select_streams v:0 ^-show_entries stream=codec_name,profile,width,height,pix_fmt,color_space,color_transfer,color_primaries ^-of default=nw=1 input.mp4
codec_name=h264
profile=High
width=1280
height=720
pix_fmt=yuv420p
color_space=bt709
color_transfer=bt709
color_primaries=bt709

v1

windows10 rtx3060l
驱动610.42


**GPT-5.6**
你这组结果已经把范围缩得很小了：`--no-vsr --no-thdr` 仍然绿屏，说明问题发生在 RTX 算法之前或之后的基础解码、颜色转换、编码管线；输入本身是标准的 H.264 8-bit 4:2:0。我会结合项目当前源码和兼容性要求，重点核对 Windows 10、RTX 3060 Laptop 以及显存纹理格式这三项。结论已经比较明确：你的素材参数没有异常，驱动也高于项目写的最低版本；真正不满足的是预编译程序声明的运行环境。`v1.0.0` 的预编译包明确要求 Windows 11 x64 和 RTX 40 系或更新，而你的组合是 Windows 10 + RTX 3060 Laptop，所以当前这个绿屏应按“项目基础管线在未支持环境上失效”处理，继续换码率或容器基本没有意义。 citeturn2view0turn2view2基本定位到了，**绿屏的主要原因很可能是预编译版本根本没有为 RTX 3060 编译 CUDA 内核**。

## 根因

`v1.0.0` 的 `CMakeLists.txt` 中写死了：

```cmake
# 89 = Ada (RTX 40 series)
set(CMAKE_CUDA_ARCHITECTURES 89)
```

也就是说，发布者提供的 EXE 只包含适用于 RTX 40 系 Ada 架构的 CUDA 内核。你的 RTX 3060 Laptop 属于 Ampere，CUDA 架构是 `sm_86`，不能直接运行只为 `sm_89` 编译的内核。项目的运行要求因此也明确写成 Windows 11 + RTX 40 系或更新。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor/blob/v1.0.0/CMakeLists.txt))

这也准确解释了为什么：

```text
--no-vsr --no-thdr
```

仍然绿屏。关闭 VSR 和 TrueHDR 后，程序没有直接复制 NV12，而是继续执行自己编写的：

```text
NV12 -> RGBA CUDA 内核
RGBA -> NV12 CUDA 内核
```

如果这些 `sm_89` 内核无法在 `sm_86` 上执行，输出显存就没有被正确填充，最后编码出来很容易是纯绿画面。代码又没有认真检查内核启动和 `cudaStreamSynchronize()` 的错误返回，所以程序可能不报错，继续生成损坏的视频。这是根据编译配置和处理路径作出的判断。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor/blob/v1.0.0/src/rtx_processor.cpp))

**这不是 RTX 3060 不支持 NVIDIA VSR。** NVIDIA 官方 RTX Video SDK 支持 64 位 Windows 10 及以上，以及 RTX 20 系或更新显卡；不支持你当前配置的是这个项目的预编译包。([developer.nvidia.com](https://developer.nvidia.com/rtx-video-sdk/getting-started?utm_source=openai))

## 解决办法：为 RTX 3060 重新编译

下载项目源码并切换到 `v1.0.0`，然后修改 `CMakeLists.txt`。

找到：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 89)
```

改成只针对 RTX 3060：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 86)
```

如果希望编译结果同时支持 RTX 20、30 和 40 系：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 75 86 89)
```

更合理的写法是：

```cmake
if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES 75 86 89)
endif()
```

这样以后可以通过 CMake 参数指定：

```bat
-DCMAKE_CUDA_ARCHITECTURES=86
```

## 编译环境

建议使用项目原本使用的版本，减少兼容性变量：

- Visual Studio 2022
- “使用 C++ 的桌面开发”
- CUDA Toolkit 12.8
- NVIDIA RTX Video SDK
- NVIDIA Video Codec SDK
- CMake
- vcpkg
- Windows 10 x64 理论上可以编译，但项目作者只主要测试了 Windows 11 + RTX 4070。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

设置 SDK 环境变量：

```bat
set NV_RTX_VIDEO_SDK=C:\SDK\RTX_Video_SDK
set NV_VIDEO_CODEC_SDK=C:\SDK\Video_Codec_SDK
```

然后静态编译：

```bat
cmake -S . -B build-static ^
  -G "Visual Studio 17 2022" ^
  -A x64 ^
  -DUSE_STATIC_FFMPEG=ON ^
  -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake ^
  -DVCPKG_TARGET_TRIPLET=x64-windows-static

cmake --build build-static --config Release -j
```

输出程序一般在：

```text
build-static\Release\RTXVideoProcessor.exe
```

把 RTX Video SDK 中的：

```text
bin\Windows\x64\rel\nvngx_vsr.dll
bin\Windows\x64\rel\nvngx_truehdr.dll
```

放到重新编译的 EXE 旁边。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

## 编译后测试顺序

先测试自定义 CUDA 内核是否能在 RTX 3060 上运行：

```bat
RTXVideoProcessor.exe -v -y -i input.mp4 ^
  --no-vsr --no-thdr baseline.mkv
```

然后提取一帧，不依赖播放器判断：

```bat
ffmpeg -ss 2 -i baseline.mkv -frames:v 1 -y baseline.png
```

如果 `baseline.png` 正常，再开启 VSR：

```bat
RTXVideoProcessor.exe -v -y -i input.mp4 ^
  --no-thdr --vsr-quality 4 output_vsr.mkv
```

提取一帧检查：

```bat
ffmpeg -ss 2 -i output_vsr.mkv -frames:v 1 -y output_vsr.png
```

你的 720p 输入启用 VSR 后，预期输出应为：

```text
2560x1440
```

## 关于 `--cpu` 仍然绿屏

这个参数并不代表纯 CPU 编解码。项目文档说明，`--cpu` 只是让颜色转换和部分处理回到主机端，RTX SDK 和 NVENC 仍然参与。源码中的 CPU 路径也依然调用 `RTXProcessor::process()`，所以它不能作为完全独立的软件参考路径。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor/blob/main/docs/PIPELINE_ARCHITECTURE.md))

因此当前最值得做的不是继续转换输入视频，而是：

1. 把 CUDA 架构从 `89` 改为 `86`。
2. 为 RTX 3060 重新编译。
3. 先验证 `--no-vsr --no-thdr` 不再绿屏。
4. 基础管线正常后再开启 VSR。

单纯升级 Windows 11、换 MKV/MP4、调整码率或者重新安装 `nvngx_vsr.dll`，都不会解决预编译 CUDA 内核只有 `sm_89` 的问题。


**User**
使用github的自动化编译或者使用colab编译可行吗





````

### ASSISTANT
我先核对这个项目当前的 GitHub Actions、构建脚本和 CUDA 架构配置，再判断 GitHub Actions 与 Colab 哪个能真正产出可在你这台 Windows 10 + RTX 3060 Laptop 上运行的程序。关键不只是“能否编译”，还包括 Windows 原生依赖、RTX Video SDK DLL 和最终运行环境。可以，但**推荐 GitHub Actions，不推荐 Colab**。

## 结论

| 方案 | 能否编译 Windows 版 | 能否直接验证你这台 RTX 3060 | 推荐度 |
|---|---:|---:|---:|
| GitHub Actions `windows-2022` | 可以 | 不可以，普通 Runner 没有你的 RTX 3060 | 高 |
| GitHub GPU Runner | 可以 | 可以运行 GPU 测试，但不一定是 RTX 3060 | 中 |
| Google Colab | 基本不适合 | 不适合验证 Windows 程序 | 低 |
| 你本机编译 | 可以 | 可以直接验证 | 最高 |

这个项目的 `v1.0.0` 和当前源码都把 CUDA 架构写成了：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 89)
```

而 RTX 3060 Laptop 属于 Ampere，CUDA 架构是 `sm_86`。因此自动化编译必须先把 `89` 改成 `86`，否则即使 GitHub Actions 成功生成 EXE，也只是重新生成一个针对 RTX 40 系的版本。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor/blob/v1.0.0/CMakeLists.txt))

## GitHub Actions 可行吗？

**可行，而且这是远程编译 Windows 版本最合适的办法。**

GitHub 普通 Windows Runner 是 Windows x64 虚拟机，适合安装 Visual Studio、CUDA Toolkit、CMake 和 vcpkg 后编译。但标准 Runner 的规格里没有你这台 RTX 3060，因此它只能验证“能不能编译”，不能验证“运行时是否还绿屏”。([docs.github.com](https://docs.github.com/en/actions/reference/runners/github-hosted-runners?utm_source=openai))

需要注意，GitHub Actions 不能只点击原项目的自动编译按钮。因为原项目的 CMake 仍然固定为 `89`，所以你需要：

1. Fork 项目。
2. 切换到 `v1.0.0`。
3. 修改 `CMakeLists.txt`：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 89)
```

改成：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 86)
```

4. 再触发 GitHub Actions 编译。
5. 下载生成的 `RTXVideoProcessor.exe`。
6. 把 NVIDIA RTX Video SDK 里的两个 DLL 手动复制到 EXE 旁边：

```text
nvngx_vsr.dll
nvngx_truehdr.dll
```

这两个 DLL 是 NVIDIA 的专有运行库，项目本身不会随发布包提供，也不应该直接提交到公开 GitHub 仓库。项目文档明确要求从 RTX Video SDK 的 `bin/Windows/x64/rel/` 目录单独取得。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

### 最小构建思路

GitHub Actions 的 Windows 工作流大致需要执行：

```bat
git clone --branch v1.0.0 https://github.com/你的账号/RTXVideoProcessor.git
cd RTXVideoProcessor

powershell -Command ^
  "(Get-Content CMakeLists.txt) -replace ^
  'set\(CMAKE_CUDA_ARCHITECTURES 89\)', ^
  'set(CMAKE_CUDA_ARCHITECTURES 86)' ^
  | Set-Content CMakeLists.txt"

cmake -S . -B build ^
  -G "Visual Studio 17 2022" ^
  -A x64 ^
  -DFFMPEG_ROOT=C:/ffmpeg

cmake --build build --config Release --parallel
```

但这还依赖下面几个东西：

```text
CUDA Toolkit 12.8
Visual Studio C++ 工具链
FFmpeg 的 include/lib/bin
NVIDIA RTX Video SDK
NVIDIA Video Codec SDK
```

项目自己的构建文档也是按照 Windows、Visual Studio、CUDA、FFmpeg 和两个 NVIDIA SDK 来设计的；静态构建还需要 vcpkg。([raw.githubusercontent.com](https://raw.githubusercontent.com/DrC0ns0le/RTXVideoProcessor/v1.0.0/BUILD.md))

## Colab 可行吗？

对于你的目标，**不建议使用 Google Colab**。

主要有三个问题：

### 1. Colab 是 Linux 环境

Colab 的官方运行环境是 Ubuntu Linux。项目的 CMake 明确包含 Windows 编译配置，并链接 Windows x64 的 NVIDIA SDK 库：

```cmake
WIN32_LEAN_AND_MEAN
NV_RTX_VIDEO_SDK
NV_VIDEO_CODEC_SDK
bin/Windows/x64/rel
```

所以在 Colab 里最多比较容易编译 Linux 版本，但这不是你 Windows 10 上需要的 `RTXVideoProcessor.exe`。Colab 官方提供的本地 Docker 运行时也以 Linux amd64 为主。([research.google.com](https://research.google.com/colaboratory/runtime-version-faq.html?utm_source=openai))

### 2. Linux 版不能直接解决 Windows 绿屏问题

即使你在 Colab 编译成功：

```text
RTXVideoProcessor
```

它也会是 Linux ELF 程序，不能直接在 Windows 下运行。你需要做 Windows 交叉编译，而 CUDA + MSVC + Windows SDK + NVIDIA RTX Video SDK 这套组合不适合在 Colab 里折腾。

### 3. Colab 的 GPU不是你的 RTX 3060

Colab 分配的 GPU 会变化，可能是 T4、L4、A100 等，而且运行时有时限。即便在 Colab GPU 上运行成功，也不能证明 Windows 10 + RTX 3060 Laptop 的 NVDEC、CUDA 色彩转换和 NVENC 路径正常。([research.google.com](https://research.google.com/colaboratory/local-runtimes.html?utm_source=openai))

## 最实际的方案

建议按这个顺序做：

1. Fork `RTXVideoProcessor`。
2. 固定到 `v1.0.0`。
3. 把：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 89)
```

改成：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 86)
```

4. 用 GitHub Actions 的 `windows-2022` 编译。
5. 下载 EXE，放入本机。
6. 复制：

```text
nvngx_vsr.dll
nvngx_truehdr.dll
```

7. 先测试基础管线：

```bat
RTXVideoProcessor.exe -v -y -i input.mp4 ^
  --no-vsr --no-thdr baseline.mkv
```

8. 抽帧检查，而不是只用播放器看：

```bat
ffmpeg -hwaccel none -i baseline.mkv ^
  -frames:v 1 -y baseline.png
```

9. 如果基础输出正常，再测试 VSR：

```bat
RTXVideoProcessor.exe -v -y -i input.mp4 ^
  --no-thdr --vsr-quality 4 output_vsr.mkv
```

需要修正一点：把 `89` 改成 `86` 是目前最值得验证的方向，但**还不能百分之百证明绿屏一定由架构导致**。因为你之前连 `--no-vsr --no-thdr` 都绿屏，说明还可能存在项目自身的 NV12/RGBA 转换或 NVENC 输入格式问题。重新编译后如果仍然绿屏，就应继续查 `src/cuda_kernels.cu` 和编码前的像素格式，而不是继续换容器或码率。

你的系统本身在 NVIDIA RTX Video SDK 的大范围要求内：SDK 页面列出的是 64 位 Windows 10 以上和 RTX 20 系以上；项目 README 中的 Windows 11 + RTX 4070 更像是作者实际测试过的配置，而不是 NVIDIA SDK 的最低硬件要求。([developer.nvidia.com](https://developer.nvidia.com/rtx-video-sdk/getting-started))

**最终建议：用 GitHub Actions 编译，回你的 RTX 3060 Laptop 上测试；不要用 Colab 编译 Windows 版本。**

### USER
workflow 我怎么写

### ASSISTANT
建议用**自托管 Runner**，直接让你的 Windows 10 + RTX 3060 Laptop 编译和测试。这样 NVIDIA SDK、CUDA 和显卡都在同一台机器上，不需要把 NVIDIA 的专有 SDK 上传到 GitHub。GitHub 官方也支持 Windows 自托管 Runner，并会自动提供 `self-hosted`、`windows`、`x64` 标签。([docs.github.com](https://docs.github.com/en/actions/how-tos/manage-runners/self-hosted-runners/add-runners?utm_source=openai))

## 1. 先修改 `CMakeLists.txt`

把项目里的：

```cmake
set(CMAKE_CUDA_ARCHITECTURES 89)
```

改成：

```cmake
if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES 86)
endif()
```

这样以后可以通过 CMake 参数覆盖架构，同时默认针对 RTX 3060 的 `sm_86` 编译。当前项目的 `CMakeLists.txt` 默认固定为 `89`，这是 RTX 40 系架构。([raw.githubusercontent.com](https://raw.githubusercontent.com/DrC0ns0le/RTXVideoProcessor/v1.0.0/CMakeLists.txt))

## 2. 配置自托管 Runner

在你的 GitHub 仓库中进入：

```text
Settings
→ Actions
→ Runners
→ New self-hosted runner
→ Windows
→ x64
```

在你的 RTX 3060 电脑上按 GitHub 页面显示的命令安装 Runner。配置标签时额外添加：

```text
rtx3060
```

以后工作流使用：

```yaml
runs-on: [self-hosted, windows, x64, rtx3060]
```

不要在公开仓库中允许陌生 Pull Request 自动运行这个 Runner。自托管 Runner 会执行工作流里的任意命令，GitHub 官方建议主要用于私有仓库。([docs.github.com](https://docs.github.com/en/actions/how-tos/manage-runners/self-hosted-runners/add-runners?utm_source=openai))

## 3. 在本机准备依赖

建议把目录准备成这样：

```text
C:\vcpkg
C:\SDK\RTX_Video_SDK
C:\SDK\Video_Codec_SDK
C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.8
```

确认以下命令可以运行：

```powershell
nvcc --version
nvidia-smi
cmake --version
```

在 Windows 系统环境变量中设置：

```text
VCPKG_ROOT=C:\vcpkg
NV_RTX_VIDEO_SDK=C:\SDK\RTX_Video_SDK
NV_VIDEO_CODEC_SDK=C:\SDK\Video_Codec_SDK
CUDA_PATH=C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.8
```

`NV_RTX_VIDEO_SDK` 应该指向包含 `include`、`lib` 和 `bin\Windows\x64\rel` 的 SDK 根目录；项目的 CMake 会从这两个环境变量寻找 NVIDIA SDK。([raw.githubusercontent.com](https://raw.githubusercontent.com/DrC0ns0le/RTXVideoProcessor/v1.0.0/CMakeLists.txt))

## 4. 创建 Workflow

在仓库中创建文件：

```text
.github/workflows/build-rtx3060.yml
```

填入：

```yaml
name: Build RTXVideoProcessor for RTX 3060

on:
  workflow_dispatch:
  push:
    branches:
      - main
      - rtx3060

permissions:
  contents: read

env:
  VCPKG_ROOT: 'C:\vcpkg'
  CUDA_PATH: 'C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.8'
  NV_RTX_VIDEO_SDK: 'C:\SDK\RTX_Video_SDK'
  NV_VIDEO_CODEC_SDK: 'C:\SDK\Video_Codec_SDK'

jobs:
  build:
    runs-on: [self-hosted, windows, x64, rtx3060]

    defaults:
      run:
        shell: pwsh

    steps:
      - name: Checkout source
        uses: actions/checkout@v4

      - name: Check build environment
        run: |
          $ErrorActionPreference = "Stop"

          Write-Host "CUDA_PATH=$env:CUDA_PATH"
          Write-Host "VCPKG_ROOT=$env:VCPKG_ROOT"
          Write-Host "NV_RTX_VIDEO_SDK=$env:NV_RTX_VIDEO_SDK"
          Write-Host "NV_VIDEO_CODEC_SDK=$env:NV_VIDEO_CODEC_SDK"

          nvcc --version
          nvidia-smi
          cmake --version

          if (!(Test-Path "$env:VCPKG_ROOT\vcpkg.exe")) {
            throw "vcpkg.exe not found: $env:VCPKG_ROOT"
          }

          if (!(Test-Path "$env:NV_RTX_VIDEO_SDK\include")) {
            throw "RTX Video SDK include directory not found"
          }

          if (!(Test-Path "$env:NV_RTX_VIDEO_SDK\bin\Windows\x64\rel\nvngx_vsr.dll")) {
            throw "nvngx_vsr.dll not found"
          }

          if (!(Test-Path "$env:NV_RTX_VIDEO_SDK\bin\Windows\x64\rel\nvngx_truehdr.dll")) {
            throw "nvngx_truehdr.dll not found"
          }

          if (!(Test-Path "$env:NV_VIDEO_CODEC_SDK\include")) {
            throw "Video Codec SDK include directory not found"
          }

      - name: Install FFmpeg dependencies with vcpkg
        run: |
          $ErrorActionPreference = "Stop"

          & "$env:VCPKG_ROOT\vcpkg.exe" install `
            --triplet x64-windows

      - name: Configure CUDA architecture for RTX 3060
        run: |
          $ErrorActionPreference = "Stop"

          $path = "CMakeLists.txt"
          $text = Get-Content $path -Raw

          if ($text -match "CMAKE_CUDA_ARCHITECTURES 89") {
            $text = $text -replace `
              "set\(CMAKE_CUDA_ARCHITECTURES 89\)", `
              "if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)`r`n    set(CMAKE_CUDA_ARCHITECTURES 86)`r`nendif()"

            Set-Content -Path $path -Value $text -Encoding utf8NoBOM
          }

          Select-String `
            -Path CMakeLists.txt `
            -Pattern "CMAKE_CUDA_ARCHITECTURES"

      - name: Configure CMake
        run: |
          $ErrorActionPreference = "Stop"

          $toolchain = "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"

          cmake -S . -B build `
            -G "Visual Studio 17 2022" `
            -A x64 `
            "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
            "-DVCPKG_TARGET_TRIPLET=x64-windows" `
            "-DCMAKE_CUDA_ARCHITECTURES=86" `
            "-DUSE_STATIC_FFMPEG=OFF"

      - name: Build Release
        run: |
          $ErrorActionPreference = "Stop"

          cmake --build build `
            --config Release `
            --parallel 2

      - name: Collect runtime DLLs
        run: |
          $ErrorActionPreference = "Stop"

          $release = "$pwd\build\Release"
          $ffmpegBin = "$env:VCPKG_ROOT\installed\x64-windows\bin"

          if (!(Test-Path "$release\RTXVideoProcessor.exe")) {
            throw "RTXVideoProcessor.exe was not generated"
          }

          if (Test-Path "$ffmpegBin") {
            Copy-Item "$ffmpegBin\*.dll" "$release" -Force
          }

          if (!(Test-Path "$release\nvngx_vsr.dll")) {
            throw "nvngx_vsr.dll was not copied to Release directory"
          }

          if (!(Test-Path "$release\nvngx_truehdr.dll")) {
            throw "nvngx_truehdr.dll was not copied to Release directory"
          }

          Get-ChildItem "$release"

      - name: Upload build artifact
        uses: actions/upload-artifact@v4
        with:
          name: RTXVideoProcessor-RTX3060
          path: build/Release
          if-no-files-found: error
          retention-days: 7
```

项目的 `vcpkg.json` 已经声明了 FFmpeg 依赖，因此这个 Workflow 会使用 vcpkg 安装 FFmpeg。([raw.githubusercontent.com](https://raw.githubusercontent.com/DrC0ns0le/RTXVideoProcessor/v1.0.0/vcpkg.json))

## 5. 运行 Workflow

提交文件后：

```text
Actions
→ Build RTXVideoProcessor for RTX 3060
→ Run workflow
```

成功后在任务页面底部下载：

```text
RTXVideoProcessor-RTX3060
```

里面应该至少有：

```text
RTXVideoProcessor.exe
nvngx_vsr.dll
nvngx_truehdr.dll
若干 FFmpeg DLL
```

## 6. 回本机测试

下载并解压后，在包含 EXE 和 DLL 的目录执行：

```bat
RTXVideoProcessor.exe -v -y ^
  -i input.mp4 ^
  --no-vsr --no-thdr ^
  baseline.mkv
```

先测试不启用 VSR 的基础管线。然后用 FFmpeg 抽帧：

```bat
ffmpeg -hwaccel none ^
  -i baseline.mkv ^
  -frames:v 1 ^
  -y baseline.png
```

如果 `baseline.png` 不再是绿屏，再测试真正的超分：

```bat
RTXVideoProcessor.exe -v -y ^
  -i input.mp4 ^
  --no-thdr ^
  --vsr-quality 4 ^
  output_vsr.mkv
```

注意：这个 Workflow 必须运行在你的 RTX 3060 电脑上，普通的 `windows-2022` GitHub 托管 Runner 没有你的显卡，最多只能验证编译是否成功，不能验证绿屏问题。项目本身也明确要求 RTX Video SDK 的两个 DLL 由用户从 NVIDIA SDK 单独取得，不能直接放进公开仓库。([github.com](https://github.com/DrC0ns0le/RTXVideoProcessor))

### USER
？不能走github action吗 我配本地环境很麻烦的

### ASSISTANT
可以走 GitHub Actions，但要区分两件事：GitHub 托管的 Windows Runner 可以负责编译；它通常没有 NVIDIA GPU，不能在云端替你验证 RTX 3060 的绿屏问题。我先按项目实际的构建文件给你整理一个“不依赖本地环境”的工作流，重点处理 SDK 和 CUDA 依赖。

### USER
我要云端验证干啥 不用云端验证 云端编译就行

### ASSISTANT
对，你的目标只是“用 GitHub 的云端 Windows Runner 编译出针对 `sm_86` 的 EXE”，不需要自托管 Runner，也不需要云端验证绿屏。我把流程收敛成云端编译版；唯一需要确认的是项目依赖的 NVIDIA RTX Video SDK 是否能从仓库或可下载地址取得。对，**完全可以只用 GitHub Actions 云端编译**。不需要自托管 Runner，也不需要 `nvidia-smi`，更不需要云端运行测试。GitHub 的 `windows-2022` Runner 有 Visual Studio 和 Windows SDK，安装 CUDA Toolkit 后可以直接编译 `sm_86`，即 RTX 3060 的架构。

前面那个自托管 Runner 方案不适合你的目标。

**`.github/workflows/build.yml`**

```yaml
name: Build RTXVideoProcessor for RTX 3060

on:
  workflow_dispatch:

permissions:
  contents: read

jobs:
  build:
    runs-on: windows-2022

    defaults:
      run:
        shell: pwsh

    steps:
      - name: Checkout
        uses: actions/checkout@v4
        with:
          submodules: recursive

      - name: Install CUDA Toolkit
        uses: Jimver/cuda-toolkit@v0.2.24
        with:
          cuda: '12.8.1'

      - name: Check tools
        run: |
          $ErrorActionPreference = "Stop"

          cmake --version
          nvcc --version

      - name: Locate vcpkg
        run: |
          $ErrorActionPreference = "Stop"

          $vcpkgCommand = Get-Command vcpkg.exe -ErrorAction Stop
          $vcpkgRoot = Split-Path $vcpkgCommand.Source

          "VCPKG_ROOT=$vcpkgRoot" | Out-File `
            -FilePath $env:GITHUB_ENV `
            -Encoding utf8 `
            -Append

          Write-Host "VCPKG_ROOT=$vcpkgRoot"

      - name: Install dependencies
        run: |
          $ErrorActionPreference = "Stop"

          & "$env:VCPKG_ROOT\vcpkg.exe" install `
            --triplet x64-windows

      - name: Set CUDA architecture to RTX 3060
        run: |
          $ErrorActionPreference = "Stop"

          $file = "CMakeLists.txt"

          if (!(Test-Path $file)) {
            throw "CMakeLists.txt not found"
          }

          $text = Get-Content $file -Raw

          $pattern = 'set\s*\(\s*CMAKE_CUDA_ARCHITECTURES\s+89\s*\)'
          $replacement = 'set(CMAKE_CUDA_ARCHITECTURES 86)'

          if ($text -notmatch $pattern) {
            Write-Host "The architecture setting was not found."
            Write-Host "Current CUDA architecture settings:"
            Select-String `
              -Path $file `
              -Pattern "CMAKE_CUDA_ARCHITECTURES" `
              -AllMatches
          }
          else {
            $text = [regex]::Replace($text, $pattern, $replacement)
            Set-Content `
              -Path $file `
              -Value $text `
              -Encoding utf8NoBOM
          }

          Select-String `
            -Path $file `
            -Pattern "CMAKE_CUDA_ARCHITECTURES" `
            -AllMatches

      - name: Configure CMake
        env:
          NV_RTX_VIDEO_SDK: ${{ github.workspace }}\third_party\RTX_Video_SDK
          NV_VIDEO_CODEC_SDK: ${{ github.workspace }}\third_party\Video_Codec_SDK
        run: |
          $ErrorActionPreference = "Stop"

          $rtxSdk = $env:NV_RTX_VIDEO_SDK
          $codecSdk = $env:NV_VIDEO_CODEC_SDK
          $toolchain = "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"

          if (!(Test-Path "$rtxSdk\include")) {
            throw @"
          RTX Video SDK not found:
          $rtxSdk

          Put the SDK under:
          third_party/RTX_Video_SDK
          "@
          }

          if (!(Test-Path "$codecSdk\include")) {
            throw @"
          NVIDIA Video Codec SDK not found:
          $codecSdk

          Put the SDK under:
          third_party/Video_Codec_SDK
          "@
          }

          cmake -S . -B build `
            -G "Visual Studio 17 2022" `
            -A x64 `
            "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
            "-DVCPKG_TARGET_TRIPLET=x64-windows" `
            "-DCMAKE_CUDA_ARCHITECTURES=86" `
            "-DUSE_STATIC_FFMPEG=OFF"

      - name: Build Release
        run: |
          $ErrorActionPreference = "Stop"

          cmake --build build `
            --config Release `
            --parallel 2

      - name: Package
        env:
          NV_RTX_VIDEO_SDK: ${{ github.workspace }}\third_party\RTX_Video_SDK
        run: |
          $ErrorActionPreference = "Stop"

          $output = "$pwd\build\Release"
          $package = "$pwd\package"

          if (!(Test-Path "$output\RTXVideoProcessor.exe")) {
            throw "RTXVideoProcessor.exe was not generated"
          }

          New-Item `
            -ItemType Directory `
            -Path $package `
            -Force | Out-Null

          Copy-Item `
            "$output\*" `
            $package `
            -Recurse `
            -Force

          $sdkBin = "$env:NV_RTX_VIDEO_SDK\bin\Windows\x64\rel"

          foreach ($dll in @(
            "nvngx_vsr.dll",
            "nvngx_truehdr.dll"
          )) {
            $source = Join-Path $sdkBin $dll

            if (Test-Path $source) {
              Copy-Item `
                $source `
                $package `
                -Force
            }
            else {
              Write-Warning "$dll was not found in $sdkBin"
            }
          }

          $ffmpegBin = "$env:VCPKG_ROOT\installed\x64-windows\bin"

          if (Test-Path $ffmpegBin) {
            Copy-Item `
              "$ffmpegBin\*.dll" `
              $package `
              -Force `
              -ErrorAction SilentlyContinue
          }

          Get-ChildItem $package

      - name: Upload artifact
        uses: actions/upload-artifact@v4
        with:
          name: RTXVideoProcessor-RTX3060-sm86
          path: package
          if-no-files-found: error
          retention-days: 7
```

但是这里有一个 GitHub Actions 无法自动绕过的前提：**RTX Video SDK 的头文件、库文件和 DLL 不一定包含在项目源码中**。如果项目没有自动下载它们，工作流会在 `Configure CMake` 步骤失败。

目录需要类似这样：

```text
RTXVideoProcessor/
├─ .github/
│  └─ workflows/
│     └─ build.yml
├─ third_party/
│  ├─ RTX_Video_SDK/
│  │  ├─ include/
│  │  ├─ lib/
│  │  └─ bin/
│  │     └─ Windows/
│  │        └─ x64/
│  │           └─ rel/
│  └─ Video_Codec_SDK/
│     ├─ include/
│     └─ Lib/
```

不要把 NVIDIA SDK 直接提交到公开仓库，可能涉及许可和仓库体积限制。可以采用以下方式之一：

- 项目源码本身已经包含 SDK：直接使用上面的 Workflow。
- 把 SDK 放在你的私有 GitHub 仓库，通过私有 submodule 拉取。
- 把 SDK 压缩包放在私有 Release，然后在 Workflow 中下载。
- 只把 SDK 的 include/lib 放到私有仓库，把 `nvngx_vsr.dll` 和 `nvngx_truehdr.dll` 作为私有构建文件提供。

如果项目源码中已经有固定的 SDK 目录，而不是 `third_party/RTX_Video_SDK`，只需要改 Workflow 中这两行：

```yaml
NV_RTX_VIDEO_SDK: ${{ github.workspace }}\third_party\RTX_Video_SDK
NV_VIDEO_CODEC_SDK: ${{ github.workspace }}\third_party\Video_Codec_SDK
```

另外，`CMAKE_CUDA_ARCHITECTURES=86` 必须保留。GitHub Runner 没有 RTX 3060 也不影响编译，因为 `nvcc` 只是在生成针对 `sm_86` 的机器码；真正的绿屏验证留到你本机下载 Artifact 后进行。