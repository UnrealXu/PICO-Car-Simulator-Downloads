# 汽车模拟驾驶开发指南

本次发布以源码阅读和模块复用为主。可安装的版本见 [2.75-179](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/releases/tag/2.75-179)。

## 环境与工程

- 开发机使用 Unreal Engine 5.7.4。公开的 [CarProject.uproject](../CarProject.uproject) 使用通用 5.7 标识。源码版引擎用户可在本地重新关联引擎。
- 准备匹配的 PICO OpenXR 插件。工程还启用了 OpenXR、眼动和手部追踪。模块依赖见 [CarProject.Build.cs](../Source/CarProject/CarProject.Build.cs) 和 [CarProjectXR.Build.cs](../Source/CarProjectXR/CarProjectXR.Build.cs)。
- 在 Windows 上安装对应的 UE C++ 工具链。Android 构建还需配置与引擎匹配的 SDK、NDK 和 JDK。[Android 配置](../Config/Android/AndroidEngine.ini) 使用最低 API 29、目标 API 35。发布自己的应用时请设置自己的包名和签名。

## 复用模块

1. 在已配置插件的环境中为项目生成工程文件，选择 `CarProjectEditor` 的 `Development Editor / Win64` 配置编译 C++。Android 专用的 `CarProjectXR` 模块还需要在 Android 目标上验证。
2. 从 [VRInput](../Content/CarConfigurator/VRInput/) 的输入映射和 [CarShowroomVR.cpp](../Source/CarProject/Private/CarShowroomVR.cpp) 入手。迁移资产时保留 `/Game/CarConfigurator/` 下的相对路径，或同步修改代码中的资源引用。
3. 复用拆车交互时，将自有车辆的可交互部件与 [CarExplodedView.cpp](../Source/CarProject/Private/CarExplodedView.cpp) 中的部件匹配逻辑对应起来。单独复用驾驶模块时，可先在自己的测试关卡里配置车辆和驾驶输入。
4. 使用自己的关卡替换 [DefaultEngine.ini](../Config/DefaultEngine.ini) 中缺失的默认地图，核对 [DefaultGame.ini](../Config/DefaultGame.ini) 和 [AndroidGame.ini](../Config/Android/AndroidGame.ini) 里的烘焙列表。检查引用后再进行 Android 打包和真机测试。

## 按任务查找源码

下表给出修改起点和建议的验收方法。涉及车辆、关卡和头显的步骤需要先准备相应资源与设备。

| 开发任务 | 源码与入口 | 建议先验证 |
| --- | --- | --- |
| 接入新车型 | [CarModelComparison.cpp](../Source/CarProject/Private/CarModelComparison.cpp) 中的 `Show`、`AlignYu7` 和 `GetYu7View` | 用自有模型改写当前双车型切换逻辑，切换两次后检查车身朝向、接地位置和视角 |
| 识别新零件 | [CarExplodedView.cpp](../Source/CarProject/Private/CarExplodedView.cpp) 中的 `Classify`、`PositionFor` 和 `ToggleIsolation` | 选中一个车轮，检查各零件所属车轮、拆解位置和还原状态 |
| 新增驾驶路线 | [CarDriveMap.h](../Source/CarProject/Public/CarDriveMap.h) 中的 `ECarDriveMap`、[CarDriveMap.cpp](../Source/CarProject/Private/CarDriveMap.cpp) 中的 `BuildRoute` 及 [CarVRDrive.cpp](../Source/CarProject/Private/CarVRDrive.cpp) 中的 `PrepareRoute` | 先在现有路线调整一个弯道，核对出生点、导航和终点，再扩展枚举与选路界面 |
| 调整天气 | [CarPicoWeather.cpp](../Source/CarProject/Private/CarPicoWeather.cpp) 中的 `SelectPreset`、`ApplyWeather` 和 `UpdateWindshield` | 在晴天与雨天间往返切换，检查降水和挡风玻璃效果能否随之恢复 |
| 更换 AI 服务 | [桌面网关](../Scripts/CarGuideGateway.py) 的 `complete` 与 [CarGuide.cpp](../Source/CarProject/Private/CarGuide.cpp) 的 `UCarGuide::Ask` | 桌面与 Android 请求路径不同。分别检查服务地址、鉴权、响应解析及服务不可用时的本地回答 |
| 扩展车机 | [CarInfotainment.cpp](../Source/CarProject/Private/CarInfotainment.cpp) 中的 `UpdateNavigation` 和 `SendClick` | 增加一个导航提示，确认换路线后提示刷新，点击区域与画面一致 |
| 实现 MR 设备展示 | [CarMRVehicle.cpp](../Source/CarProject/Private/CarMRVehicle.cpp) 中的 `PlaceVehicleAt`、`SetMRVehicleScale` 和 `RotateMRVehicle` | 为新对象适配包围盒和旋转中心，连续缩放、旋转后检查底面是否仍贴合放置面 |

### 练习一：让拆解系统识别左前轮

1. 准备两个独立的静态网格体资产，分别命名为 `SM_Tire_FrontLeft` 和 `SM_Rim_FrontLeft`。当前实现读取网格体资产名并转为小写，仅修改场景大纲里的显示名称不会改变分类。
2. 在 `Classify` 中跟踪 `sm_tire` 和 `sm_rim` 两个前缀。名称包含 `left` 且不含 `rear` 时，两者应归入 `FrontLeft`，部件类型分别为 `Tire` 和 `Rim`。
3. 在已接入拆解模块的测试场景中检查分组，再测试单独显示和还原。用 `SM_Tire_RearLeft` 做对照，预期归入 `RearLeft`。若资源采用其他命名规则，先调整分类，再调拆解位移。

### 练习二：不启动 UE，检查桌面讲解网关

在未设置 `DASHSCOPE_API_KEY` 的终端中，从仓库根目录运行 `python Scripts/CarGuideGateway.py`，不要传入 `--prompt-key`。另开一个终端执行以下命令。

```sh
python -c "import http.client as h, json; c=h.HTTPConnection('127.0.0.1',17836,timeout=5); c.request('POST','/guide',json.dumps({'question':'test'}),{'Content-Type':'application/json'}); r=c.getresponse(); print(r.status,r.read().decode())"
```

预期返回 HTTP 503 和 `missing_key`。这表明网关收到了有效请求，并在缺少密钥时停止处理。该练习不调用云端模型，也不验证 Android 端。完成后在网关终端按 Ctrl+C 停止服务。

## 资源边界

公开的 [Content](../Content/CarConfigurator/) 包含输入资源、部分座舱与天气材质、界面图标和讲解音频。完整车辆、地图、场景、字体、媒体与部分材质依赖未随源码发布。缺少依赖的材质可能无法预览。请自行准备获授权的替代资源，并检查脚本中的输入输出路径。

[Scripts](../Scripts/) 包含在 UE 编辑器中运行的资源处理工具及独立脚本。部分工具会创建或覆盖工程资产，请先在自己的工程副本中检查路径和依赖。

## AI 讲解

桌面端本地网关可用 Python 3 启动。在仓库根目录运行以下命令，按提示输入自己的服务密钥。

```sh
python Scripts/CarGuideGateway.py --prompt-key
```

网关监听 `127.0.0.1:17836`。调用云服务会发送提问和相关展品上下文，并可能产生服务费用。Android 端通过 [Android 接口](../Source/CarProject/CarGuide_Android.xml) 读取应用私有目录的本地配置，未配置时可使用本机资料。请勿把密钥写入代码、资产、安装包或版本库。
