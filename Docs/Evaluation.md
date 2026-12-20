# 汽车模拟驾驶｜100 分评审维度与证据索引

**PICO Space Program 2026 · 沉浸内容创作**　[评委自助体验 5 分钟](QuickExperience.md#评委自助体验) · [现场路演 5 分钟](QuickExperience.md#现场路演) · [技术架构](TechnicalArchitecture.md) · [返回首页](../README.md)

下表按[大赛评分标准](https://spaceprogram-cn.picoxr.com/#criteria)和[参赛规则第 5 页](https://spaceprogram-cn.picoxr.com/docs/pico-space-program-rules.pdf#page=5)整理。分值为官方权重，未给作品自评分。点击画面查看示例，点击源码定位到对应实现。

| 评审维度 | 建议核查的问题 | 体验与证据 |
| --- | --- | --- |
| [创新](#创新) · 25 分 | 从整车切到一个零件，讲解能否跟上选择？ | [拆解画面](../screenshots/mr-disassembly.jpeg) · [部件上下文](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L3821-L3839) |
| [界面视觉](#界面视觉) · 15 分 | 视角不变时，雨雪怎样改变前方视野？ | [雷雨](../screenshots/rain-lightning.jpg) · [扫雪](../screenshots/snow-wipers.jpg) · [挡风玻璃](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarPicoWeather.cpp#L346-L376) |
| [交互体验](#交互体验) · 15 分 | 怎样从注视选择过渡到双手操作？ | [双手缩放](../screenshots/mr-scale.jpg) · [眼动输入](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L6533-L6551) · [抓取](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarMRVehicle.cpp#L176-L222) |
| [功能设计](#功能设计) · 25 分 | 从选路到结束试驾，玩家能做哪些决定？ | [选路](../screenshots/route.jpg) · [导航](../screenshots/navigation.jpg) · [路线生成](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarDriveMap.cpp#L489-L522) |
| [完成度](#完成度) · 10 分 | 怎样恢复驾驶、重新体验和复用模块？ | [碰撞恢复](../screenshots/collision.jpg) · [终点统计](../screenshots/arrival.jpg) · [开发练习](Development.md#按任务查找源码) |
| [路演表现](#路演表现) · 10 分 | 现场如何用一次连贯操作呈现核心体验？ | [路演脚本](QuickExperience.md#现场路演) · [实机视频](https://www.bilibili.com/video/BV1Z71CzUEeh/) |

## 创新

把奥迪 A5 放到房间里，选中左前轮并单独观察轮毂，再换一个部件。对照[讲解面板](../screenshots/guide.jpg)，看部件名称和说明是否随选择变化。还原后可以进入同一车型的驾驶舱，完成从观察结构到操作车辆的转换。

[讲解上下文](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L3797-L3844)会带入当前部件名称和说明。[内置讲解音频](../Content/CarConfigurator/GuideSpeech/)可直接用于演示。在线 AI 问答另需配置服务，详见[请求与本地回退](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarGuide.cpp#L200-L244)。内置音频的播放不能证明云端问答已接通。

## 界面视觉

| 观察位置 | 画面 | 观察重点 |
| --- | --- | --- |
| 展厅 | [车身](../screenshots/showroom.jpg) · [内饰](../screenshots/interior.jpg) | 改变选配后比较漆面、座椅与饰条的材质差异。 |
| 主驾 | [座舱](../screenshots/cockpit.jpg) · [导航](../screenshots/navigation.jpg) | 固定坐姿，检查仪表与中控字样是否可读，面板是否遮挡道路。 |
| 前挡 | [天气面板](../screenshots/weather.jpg) · [暴雪](../screenshots/snow-drive.png) | 观察雨刷扫过前后车道线的变化。参见[天气预设](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarPicoWeather.cpp#L133-L162)。 |

## 交互体验

1. **看准再捏合。** 打开菜单并改变选配。代码会检查眼动数据是否有效，见[注视方向的读取](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L6533-L6551)。
2. **一只手搬动，两只手调整。** 先拖动汽车，再改变双手间距与方向。对照[车辆放置](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarMRVehicle.cpp#L77-L105)和[双手操作](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarMRVehicle.cpp#L176-L222)。
3. **把面板移开再找回。** 拖动空间面板，通过「更多」中的「窗口归位」恢复布局。见[拖动窗口](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L1730-L1774)和[归位](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L1838-L1860)。这里展示的是 OpenXR 应用内的三维面板，不代表操作系统级多窗口能力。

## 功能设计

- **车型与拆解**　A5 支持拆解及试驾，YU7 用于静态对比。可核对[车型切换](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarModelComparison.cpp#L24-L60)、[试驾限制](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarSpatialConfigurator.cpp#L5392-L5402)和[12 个总成](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarExplodedView.cpp#L30-L43)。
- **驾驶与道路**　在盐湖、山间和滨海路线中任选一条。检查[挡位切换](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L280-L310)、[模式限速](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L218-L226)和[导航更新](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarInfotainment.cpp#L472-L500)。舒适、标准、运动的代码限速分别为 70、90、110 km/h。
- **环境与反馈**　在同一视角切换天气，再查看[道路来车](../screenshots/traffic.jpg)与[碰撞后的恢复选项](../screenshots/collision.jpg)。复评时可跑到终点，核对里程、用时与最高时速。

## 完成度

**体验闭环**　中途可以停车挂 P 挡并结束试驾。抵达终点可选择重新试驾、换路线或返回展厅。参见[碰撞恢复逻辑](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L328-L352)与[返回展厅](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/blob/a9309f7020ef10459a889770f9c6db198348d5a9/Source/CarProject/Private/CarVRDrive.cpp#L997-L1010)。

**开发延续性**　原创源码采用 [Apache 2.0](../LICENSE)。可从[识别左前轮](Development.md#练习一让拆解系统识别左前轮)开始，尝试添加一组自有零件。仓库公开核心代码、工具和部分资源，完整车型及场景等依赖见[资源边界](Development.md#资源边界)。

**版本核对**　[2.75-179 安装包](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/releases/tag/2.75-179) · [SHA-256](../SHA256SUMS.txt) · [公开源码快照](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/tree/a9309f7020ef10459a889770f9c6db198348d5a9)。源码链接用于定位实现，正式参赛版本以提交记录为准。

## 路演表现

[5 分钟现场路演](QuickExperience.md#现场路演)围绕一个车轮展开，从放置整车、拆解与讲解，走到驾驶、天气和开发复用。现场表现由评委评定。没有设备时可通过[功能图览](../README.md#功能图览)按环节查看。
