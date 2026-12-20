# 技术架构｜从手势到驾驶舱

[评审证据](Evaluation.md) · [5 分钟体验](QuickExperience.md) · [开发指南](Development.md) · [返回首页](../README.md)

项目使用 Unreal Engine 5.7.4 与 PICO OpenXR。下面按功能协作关系组织源码，箭头表示主要数据或操作方向。多个功能由同一个 C++ 类在不同文件中实现，例如展车手势和空间配置都属于 `UCarSpatialConfigurator`。

## 模块关系

```mermaid
flowchart TD
    X["PICO OpenXR 与 UE 输入"] --> S["空间配置器"]
    S --> M["MR 放置与双手操作"]
    S --> E["部件分组与拆解"]
    E --> G["选中部件的名称与说明"]
    G --> N["内置讲解与可选在线问答"]
    S --> D["选路与驾驶控制"]
    R["道路采样与交通"] --> D
    D --> C["座舱与车机导航"]
    S --> W["天气预设"]
    W --> V["降水与挡风玻璃效果"]
```

| 入口 | 需要追踪的状态 | 源码 |
| --- | --- | --- |
| Android XR | 扩展名、控制器交互配置 | [CarProjectXR](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProjectXR/Private/CarProjectXR.cpp#L16-L54) · [构建依赖](../Source/CarProject/CarProject.Build.cs) |
| 空间输入 | 视线起点与方向、双手间距 | [眼动读取](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L6533-L6551) · [双手抓取](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarMRVehicle.cpp#L176-L222) |
| 展车与部件 | 当前车型、部件归属、独立显示 | [车型](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarModelComparison.cpp#L24-L60) · [部件选择](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L445-L483) |
| 讲解 | 选中部件、问题上下文、服务可用性 | [问题构造](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L3811-L3844) · [Android 请求](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarGuide.cpp#L200-L244) · [桌面网关](../Scripts/CarGuideGateway.py) |
| 道路与座舱 | 路线、挡位、导航提示 | [路线](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarDriveMap.cpp#L489-L522) · [换挡](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L280-L310) · [导航](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarInfotainment.cpp#L472-L500) |
| 环境 | 当前天气、雨雪表现 | [预设选择](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarPicoWeather.cpp#L158-L178) · [前挡更新](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarPicoWeather.cpp#L346-L376) |

## 从一个车轮读懂拆解

1. **识别**　[读取资产名](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L178-L181)时先转成小写。[分类函数](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L67-L80)根据前缀判断轮胎、轮毂、制动盘或卡钳，再用左右和前后标记判断属于哪个车轮。
2. **展开**　[总成表](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L30-L43)记录名称、说明、图标与位移。[位置计算](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L362-L393)决定部件展开与还原时的空间位置。
3. **观察**　[独立显示](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L468-L485)改变当前可见部件。[拖动](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L609-L625)让用户把部件拉近查看。
4. **讲解**　[组合上下文](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L3821-L3839)时取出所选部件的名称和说明。替换自有模型时，需要同步检查分组、说明和音频映射。

动手试试：[给两个静态网格体命名并检查左前轮分组](Development.md#练习一让拆解系统识别左前轮)。

## 驾驶流程

```mermaid
flowchart TD
    A["展厅选车"] --> B["MR 放置与拆解"]
    B --> C["还原 A5 并切回沉浸模式"]
    A --> D["选路线并进入主驾"]
    C --> D
    D --> E["P 挡点火后挂 D 挡"]
    E --> F["驾驶与导航"]
    F --> G["碰撞后选择恢复"]
    G --> F
    F --> H["抵达终点查看统计"]
    H --> D
    H --> A
    F --> I["中途停车挂 P 挡并结束"]
    I --> A
```

**建议的阅读顺序**　从[选择路线](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L4536-L4554)进入[准备道路](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L924-L953)，再看[动力更新](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L238-L267)。碰撞后查看[恢复逻辑](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L328-L352)，正常退出则看[返回展厅](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L997-L1010)。要增加新路线，先核对[地图枚举](../Source/CarProject/Public/CarDriveMap.h)以及界面中的选路入口。
