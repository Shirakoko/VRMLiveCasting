# VRMLiveCasting · Win64

基于 UE 5.5.4、VRM4U、MediaPipe Tasks 和 OpenCV 的本地虚拟主播工具。运行说明见 [使用说明](Docs/使用说明.md)。先把 BuildOutput/Windows 整个目录解压/复制，再打开 VRMLiveCasting.exe。

仓库中的 `Ciesta.vrm` 是作者 Kuroneko 制作并提供的测试模型，随源码保存，但不打进 Windows 发行包。模型内的署名和使用条款保持不变。

## 重新构建

需要 Windows x64、UE 5.5.4、VS 2022 的 C++ 游戏开发工具、带 C++/WinRT 头文件的 Windows SDK 和 Python 3.12。使用 PowerShell 7 从工程根目录运行：

```powershell
.\Tools\Setup.ps1
.\Tools\Build.ps1
.\Tools\Smoke.ps1 -Model .\Ciesta.vrm
```

Setup 下载并校验 VRM4U、动捕权重和静态链接的 libwebp，打包并测试 LiveTracker。已有 0.1 开发环境可只运行 `Tools/SetupWebP.ps1` 补齐 WebP 依赖。Build 构建 Editor 和 Shipping，Cook Entry、VRM4U 模板和背景材质，Stage 组装 BuildOutput/Windows。首次着色器编译需要较长时间。只在干净的交付目录上发布；不要将以前版本用户放入的额外文件打包。M_Chroma.uasset 已提供；修改背景材质时可通过 UE PythonScript 命令行运行 Tools/create_backdrop.py 重新生成（启用 PythonScriptPlugin 和 EditorScriptingUtilities）。

Smoke 不访问摄像头。默认使用模拟动作，覆盖表情、模型恢复、图层合成像素、场景迁移和切换；可用 `-Video` 改用本地视频，用 `-Width` / `-Height` 检查其他窗口尺寸。交互式 Windows 桌面上可用 `-WindowCapture` 测试两个独立的合成测试窗口，或用 `-StressMinutes 30` 额外测量双窗口画布的持续帧率和进程工作集增长。测试不会捕捉其他应用。截图和报告写入 %LOCALAPPDATA%/VRMLiveCasting/Saved；场景测试写入独立目录，不改用户预设。不要把含角色的截图放入分发目录。

## 数据流

- UE 的 StudioMode 管理角色、相机和输出；StudioUI 负责 Slate 控件和 Win32 对话框。StudioWindowCapture 通过 Windows Graphics Capture 接收窗口图像，使用 D3D11 GPU 复制给 UE。底色、静态图片和实时窗口合成到背景平面，工作台和 OBS 输出共用同一画面。动捕偏好写入用户 GameUserSettings.ini，工作画面和场景预设写入 Saved/Scenes/Studio.json；窗口句柄和像素不落盘。
- Tracker/tracker.py 独占摄像头，单槽缓冲丢弃陈旧帧。Face Landmarker 和 Pose Landmarker Lite 使用同一输入帧与递增时间戳。
- UE 在 127.0.0.1 上选择空闲 UDP 端口并启动子进程。JSON v1 使用 seq、ts（Unix 毫秒）、state、head（按行展开的旋转矩阵）、face（检测标记）、blend（表情分数）、body（左右肩、肘、腕、髋的 x/y/z/置信度）。UE 每次消费最新序号，按通道超时回正。
- Tracking 解算头身方向、表情映射、滤波和置信度回退；LiveAnim 在骨架参考空间中解算上半身与双臂，并运行 VRM4U 弹簧骨骼。第一版不跟踪手指和下肢。
- 角色载入时重建运行时变形目标的 SectionIndices，以兼容 VRM4U 20261211。输出采用独立 Slate 窗口，共享 1080p RenderTarget；OBS 窗口采集尺寸还取决于桌面缩放及客户区实际大小。

## 验收边界

用于本机测试，尚非公开发布认证版本。待实体摄像头和 OBS 联调、VRM 0.x / 多作者模型测试、纯净 Windows 机器、端到端延迟及 2 小时稳定性测试。仅加载可信来源的本地 VRM 和视频。参见 [第三方说明](Docs/第三方说明.md)。
