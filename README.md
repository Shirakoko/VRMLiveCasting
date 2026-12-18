# VRMLiveCasting 0.5 · Windows 测试版

用本地 VRM 模型、摄像头动捕和自定义图层搭建直播画面，在工作台混音后直接 RTMP / RTMPS 推流，不用安装 OBS。仍可把画面交给 OBS。基于 UE 5.5.4、VRM4U、MediaPipe Tasks 和 OpenCV。

[快速上手](#快速上手) · [自定义背景](#自定义背景) · [窗口和屏幕图层](#窗口和屏幕图层) · [独立直播](#独立直播) · [输出到 OBS](#输出到-obs) · [本地开发与打包](#本地开发与打包)

## 快速上手

1. 解压或复制完整的 Windows 发行目录（本地构建为 `BuildOutput/Windows`），双击 `VRMLiveCasting.exe`。不要单独移动 EXE；若提示缺少运行库，可安装 `Engine/Extras/Redist/en-us` 下的 UE 先决条件安装程序。
2. 在「角色」点「选择 VRM 模型」，打开随包提供的 `Samples/Ciesta.vrm`，或把自己的 `.vrm` 拖进工作台。示例角色 Ciesta（作者 Kuroneko）经作者授权随包提供，模型内的署名和使用条款保持不变。
3. 在「动捕」从摄像头 **0** 试起，点「启动摄像头」。正对镜头，让头、肩、肘和手腕入镜；左下角显示「面部 追踪中」后点右下角「校准」（也可按 **F6**）。

没有摄像头也能试播：打开「动捕 → 高级选项 → 模拟动作」。这里也能回放本地视频、开关镜像，以及调整灵敏度、防抖、眨眼阈值和嘴型幅度。程序不会自动开启摄像头或录制原始画面；找不到摄像头时，先检查设备编号、Windows 摄像头权限和其他程序是否占用。

![动捕页面：模拟动作、追踪状态和校准入口](Docs/images/tracking.png)

## 自定义背景

在「图层」点「＋ 图片」选择 `bedroom.jpg`，或直接把图片拖到工作台。支持 PNG、JPG/JPEG 和静态 WebP。示例使用「等比铺满」，保留比例并裁掉超出画布的部分；想显示完整图片则改为「等比适应」。角色固定在最前，纯色底固定在最底，默认是绿幕。

![自定义背景：bedroom.jpg 等比铺满工作台画布](Docs/images/bedroom-background.png)

## 窗口和屏幕图层

1. 点「图层 → ＋ 窗口」选应用，或点「＋ 屏幕」选一块显示器。状态显示「捕捉中」就能看到实时画面。捕捉整屏会包括通知；请尽量把工作台和 OBS 预览移到未捕捉的屏幕，避免画面套娃。
2. 选中图层后，可用「快速布局 → 演示 · 捕捉画面靠左」。想像图中一样让角色站在右侧，另到「镜头」解锁后把角色向右拖；快速布局只调整图层。

![窗口图层示例：左侧实时捕捉网易云音乐，右侧为 VRM 角色](Docs/images/netease-window-layer.png)

图片、窗口和屏幕的编辑方式一样：拖动调整位置，拖角或滚轮缩放，按住 **Alt** 暂停吸附；下方属性可调裁剪和不透明度。眼睛控制显示，锁控制编辑；添加两个或更多图层后，可以拖动未锁定图层的六点把手重新排序。每个场景最多 8 层，其中窗口和屏幕合计最多 5 路。

画面捕捉需要 Windows 10 1903 或更新版本及 DirectX 11，单路尺寸上限为 4096 × 4096 像素。窗口最小化、隐藏或关闭时只露出下方图层，不会改抓桌面。重启后若要恢复捕捉，选中并解锁原图层，点击「来源」旁的文字重新选择窗口或屏幕，位置和裁剪会保留。

## 镜头、表情与场景

- **镜头**：点右上角的锁解锁，在「镜头」选大头、胸像、半身或全身。在非图层页，左键拖动角色、右键转向、滚轮缩放，双击恢复半身。构图完成后再上锁；光照强度和颜色在锁定时也能调整。
- **表情**：点击画布下方的按钮，或在主窗口按 **F1–F5** 切换自动、开心、生气、难过、惊讶。
- **场景**：点击顶部「保存」才会更新预设，也可从下拉菜单另存为其他场景。新建空场景会继承当前角色和构图，但背景恢复默认。预设引用图片原文件，不会复制图片，请保留原文件。

## 独立直播

1. 点预览右下角的「直播工作台」打开悬浮抽屉。在「音频来源」点 **＋**，通过「音频输入采集」选择麦克风。点「应用程序或桌面音频」后，用下拉菜单二选一：应用程序音频只收某个程序及其子进程（需要 Windows 11）；桌面音频收指定播放设备的全部声音，包括通知。
2. 在「音频混音器」说话或播放声音，确认双声道电平跳动。每路可单独调音量或静音；换场景不影响声音，也无需先把应用加成画面图层。重启后来源保留但不会自动采集。选中来源 →「属性」重新启用；应用还需重新选择正在运行的进程。
3. 点「推流设置」，填平台提供的服务器地址和推流码，默认 1080p / 30 FPS / 6000 kbps。也可选择 720p、60 FPS 或调整码率。RTMPS 会验证服务器证书；推流码默认只在本次运行有效，可选用 Windows 加密记住。
4. 点「开始推流」，确认状态栏显示「直播中」及码率，再到平台确认已收到预览。断线会自动尝试重连；点「停止推流」后不再重连。抽屉展开、收起不改变预览大小，拖顶部细条可调整高度。

## 输出到 OBS

1. 点预览右下角「直播工作台 → 开启 OBS 输出」，保持弹出的窗口打开且不要最小化。
2. 在 OBS 的「来源」添加「窗口采集」，选中 `VRMLiveCasting - OBS`，启用「客户区采集」。工作台里的选框、辅助线和工具栏不会出现在输出里。
3. 想把整个场景播出去就保留原画；只要角色时，使用纯绿或纯蓝底，并在 OBS 给采集源加「色度键」。窗口和屏幕图层不采集声音，麦克风和应用声音在 OBS 里另外添加。避免把正在预览本软件画面的 OBS 窗口再作为图层抓回来。

## 本地开发与打包

需要 Windows x64、UE **5.5.4**、Visual Studio 2022（安装「使用 C++ 的游戏开发」工作负载）、带 C++/WinRT 头文件的 Windows SDK，以及 x64 Python 3.12。使用 PowerShell 7，在工程根目录运行：

```powershell
.\Tools\Setup.ps1
```

Setup 下载并校验 VRM4U、动捕权重、libwebp 和用于推流的 LGPL FFmpeg 动态库，打包并测试 LiveTracker。从 0.4 升级的现有开发环境可运行 `Tools/SetupFFmpeg.ps1` 补齐新依赖。

### 用 VS 启动 UE 和调试

1. 右键 `VRMLiveCasting.uproject`，选择「Generate Visual Studio project files」（Windows 11 可能需要先点「显示更多选项」）。
2. 打开生成的 `VRMLiveCasting.sln`，选择 **Development Editor / Win64**，将 `VRMLiveCasting` 设为启动项目，按 **F5** 启动 Unreal Editor。
3. 在 UE 中打开默认的 Entry 地图并点「播放」。可以先在 `AStudioMode::BeginPlay` 或 `AStudioMode::BuildUI` 下断点，确认工作台启动。改动 C++ 后可以退出 Editor，从 VS 重新生成再启动；不要用 Shipping 包验证 Editor 断点。

如果 VS 编译因中文文件名报 `Path fragment … contains invalid directory separators`，可以在仓库根目录运行 `git config --local core.quotepath false` 后重试。`Tools/Build.ps1` 已为脚本构建处理此问题。

本机验证时，`UnrealEditor -game -StudioTest` 自动加载 `Ciesta.vrm` 在 VRM4U 设置预览网格时出现过崩溃。遇到这类问题，可以先在 VS 调用栈中查看 `AStudioMode::LoadAvatar`，再用打包版与 Smoke 区分 Editor 和 Shipping 的行为。

二开时可以从 [StudioUI.cpp](Source/VRMLiveCasting/StudioUI.cpp)（工作台与 OBS 窗口）、[StudioWorkspace.cpp](Source/VRMLiveCasting/StudioWorkspace.cpp)（图层、镜头和场景）、[StudioWindowCapture.cpp](Source/VRMLiveCasting/StudioWindowCapture.cpp)（应用窗口捕捉）入手。动捕解算见 [Tracking.cpp](Source/VRMLiveCasting/Tracking.cpp) 和 [LiveAnim.cpp](Source/VRMLiveCasting/LiveAnim.cpp)，跟踪进程入口是 [tracker.py](Tracker/tracker.py)。修改 Python 跟踪逻辑后，重新运行 Setup 更新 LiveTracker。

### 打包 Win64 和冒烟测试

```powershell
.\Tools\Build.ps1
.\Tools\Smoke.ps1 -Model .\BuildOutput\Windows\Samples\Ciesta.vrm
.\Tools\SmokeLive.ps1 -Package .\BuildOutput\Windows
```

Build 构建 Editor 和 Shipping，Cook Entry、VRM4U 模板和背景材质，由 Stage 把跟踪进程、推流运行库、示例模型和说明放入 `BuildOutput/Windows`。可用 `-Archive BuildOutput/Live05` 保留现有测试包；用 `-Engine` 指定其他 UE 安装的 `Engine` 目录。首次着色器编译需要较长时间。只在干净的交付目录上发布；不要打包其他角色、测试接收视频、截图或旧版本残留文件。

`M_Chroma.uasset` 已提供；修改背景材质时，可以启用 PythonScriptPlugin 和 EditorScriptingUtilities，通过 UE PythonScript 命令行运行 `Tools/create_backdrop.py` 重新生成。

Smoke 不访问摄像头。默认使用模拟动作，覆盖表情、模型恢复、图层合成像素、场景迁移和切换；可用 `-Video` 改用本地视频，用 `-Width` / `-Height` 检查其他窗口尺寸。交互式 Windows 桌面上可用 `-WindowCapture` 测试五个合成窗口，或用 `-StressMinutes 30` 额外测量持续帧率和进程工作集增长（两个 1080p 测试窗口加三个小窗口）。可选的 `-DisplayCapture` 还会验证主屏幕首帧，但不会将桌面画面加入测试截图或保存。截图和报告写入 %LOCALAPPDATA%/VRMLiveCasting/Saved；场景测试写入独立目录，不改用户预设。不要把含角色的截图放入分发目录。

SmokeLive 只推到本机测试接收端，会在 `Saved/LiveSmoke` 留下测试视频。可用 `-Height 720 -Fps 60`、`-Software`、`-Reconnect -Seconds 12`、`-ApplicationAudio`（会播放两路低音量合成测试音）或 `-RejectUntrustedTls` 分别验证画质、软件编码、重连、应用收音及 RTMPS 证书拒绝。用 `-Seconds 1800` 做 30 分钟稳定性验证。

发行版的场景和最后画面保存在 `%LOCALAPPDATA%/VRMLiveCasting/Saved/Scenes/Studio.json`。0.2 场景迁移时会在原文件旁保留 `Studio.json.v1.bak`。

## 数据流

- UE 的 StudioMode 管理角色、相机和输出；StudioUI 负责 Slate 控件和 Win32 对话框。StudioWindowCapture 通过 Windows Graphics Capture 接收窗口或屏幕图像，使用 D3D11 GPU 复制给 UE。底色、静态图片和实时画面合成到背景平面，工作台和 OBS 输出共用同一画面。动捕偏好写入用户 GameUserSettings.ini，工作画面和场景预设写入 Saved/Scenes/Studio.json；本机窗口和屏幕句柄及捕捉内容不落盘。
- Tracker/tracker.py 独占摄像头，单槽缓冲丢弃陈旧帧。Face Landmarker 和 Pose Landmarker Lite 使用同一输入帧与递增时间戳。
- UE 在 127.0.0.1 上选择空闲 UDP 端口并启动子进程。JSON v1 使用 seq、ts（Unix 毫秒）、state、head（按行展开的旋转矩阵）、face（检测标记）、blend（表情分数）、body（左右肩、肘、腕、髋的 x/y/z/置信度）。UE 每次消费最新序号，按通道超时回正。
- Tracking 解算头身方向、表情映射、滤波和置信度回退；LiveAnim 在骨架参考空间中解算上半身与双臂，并运行 VRM4U 弹簧骨骼。第一版不跟踪手指和下肢。
- 角色载入时重建运行时变形目标的 SectionIndices，以兼容 VRM4U 20261211。输出采用独立 Slate 窗口，共享 1080p RenderTarget；OBS 窗口采集尺寸还取决于桌面缩放及客户区实际大小。
- 独立推流从同一 RenderTarget 异步回读，不采集工作台。WASAPI 音频混合成 48 kHz 立体声，以 H.264 / AAC 通过 FFmpeg 输出 RTMP 或 RTMPS。直播设置独立于场景保存在 `Saved/Live/Settings.json`，不会保存明文推流码或录制直播。

## 验收边界

用于本机测试，尚非公开发布认证版本。待实体摄像头和 OBS 联调、VRM 0.x / 多作者模型测试、纯净 Windows 机器、端到端延迟及 2 小时稳定性测试。仅加载可信来源的本地 VRM 和视频。参见 [第三方说明](Docs/第三方说明.md)。
