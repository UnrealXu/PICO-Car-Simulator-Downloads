# 汽车模拟驾驶开发指南

本次发布以源码阅读和模块复用为主。可安装的版本见 [2.75-179](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/releases/tag/2.75-179)，该 APK 早于本次源码发布。

## 环境与工程

- 开发机使用 Unreal Engine 5.7.4。公开的 [CarProject.uproject](../CarProject.uproject) 使用通用 5.7 标识。源码版引擎用户可在本地重新关联引擎。
- 准备匹配的 PICO OpenXR 插件。工程还启用了 OpenXR、眼动和手部追踪。模块依赖见 [CarProject.Build.cs](../Source/CarProject/CarProject.Build.cs) 和 [CarProjectXR.Build.cs](../Source/CarProjectXR/CarProjectXR.Build.cs)。
- 在 Windows 上安装对应的 UE C++ 工具链。Android 构建还需配置与引擎匹配的 SDK、NDK 和 JDK。[Android 配置](../Config/Android/AndroidEngine.ini) 使用最低 API 29、目标 API 35。发布自己的应用时请设置自己的包名和签名。

## 复用模块

1. 在已配置插件的环境中为项目生成工程文件，选择 `CarProjectEditor` 的 `Development Editor / Win64` 配置编译 C++。Android 专用的 `CarProjectXR` 模块还需要在 Android 目标上验证。
2. 从 [VRInput](../Content/CarConfigurator/VRInput/) 的输入映射和 [CarShowroomVR.cpp](../Source/CarProject/Private/CarShowroomVR.cpp) 入手。迁移资产时保留 `/Game/CarConfigurator/` 下的相对路径，或同步修改代码中的资源引用。
3. 复用拆车交互时，将自有车辆的可交互部件与 [CarExplodedView.cpp](../Source/CarProject/Private/CarExplodedView.cpp) 中的部件匹配逻辑对应起来。单独复用驾驶模块时，可先在自己的测试关卡里配置车辆和驾驶输入。
4. 使用自己的关卡替换 [DefaultEngine.ini](../Config/DefaultEngine.ini) 中缺失的默认地图，核对 [DefaultGame.ini](../Config/DefaultGame.ini) 和 [AndroidGame.ini](../Config/Android/AndroidGame.ini) 里的烘焙列表。检查引用后再进行 Android 打包和真机测试。

## 资源边界

公开的 [Content](../Content/CarConfigurator/) 包含输入资源、部分座舱与天气材质、界面图标和讲解音频。完整车辆、地图、场景、字体、媒体与部分材质依赖未随源码发布。缺少依赖的材质可能无法预览。请自行准备获授权的替代资源，并检查脚本中的输入输出路径。

[Scripts](../Scripts/) 包含在 UE 编辑器中运行的资源处理工具及独立脚本。部分工具会创建或覆盖工程资产，请先在自己的工程副本中检查路径和依赖。

## AI 讲解

桌面端本地网关可用 Python 3 启动。在仓库根目录运行以下命令，按提示输入自己的服务密钥。

```sh
python Scripts/CarGuideGateway.py --prompt-key
```

网关监听 `127.0.0.1:17836`。调用云服务会发送提问和相关展品上下文，并可能产生服务费用。Android 端通过 [Android 接口](../Source/CarProject/CarGuide_Android.xml) 读取应用私有目录的本地配置，未配置时可使用本机资料。请勿把密钥写入代码、资产、安装包或版本库。
