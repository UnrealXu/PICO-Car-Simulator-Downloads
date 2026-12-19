# 汽车模拟驾驶
![UE 5.7.4](https://img.shields.io/badge/Unreal_Engine-5.7.4-20252b) ![PICO OpenXR](https://img.shields.io/badge/PICO-OpenXR-006cb6) ![C++](https://img.shields.io/badge/C%2B%2B-Source-00599c) [![Apache 2.0](https://img.shields.io/badge/Code-Apache_2.0-237a47)](LICENSE)

[下载 APK](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/releases/tag/2.75-179) · [实机演示](https://www.bilibili.com/video/BV1Z71CzUEeh/) · [查看源码](Source/CarProject/Private/) · [开发指南](Docs/Development.md) · [开源与商业合作](#开源与商业合作)

【PICO Space Program 参赛作品】

**参赛赛道**　沉浸内容创作

**技术栈**　Unreal Engine 5 + PICO OpenXR + AI

**MR徒手拆车，AI讲解，VR试驾开上雪山。用眼动和手势玩转 MR 拆车，再坐进 VR 主驾，切换13种实时天气，体验沉浸式实时驾驶。**

上一刻，你还在卧室里徒手拆车。下一刻，你已经坐进奥迪 A5，亲手点火开上雪山。用眼动和手势探索 MR 展车，听内置 AI 讲解，再切到 VR 主驾，体验 13 种可实时切换的天气和车机导航。

[下载 PICO Space Pro APK](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/releases/tag/2.75-179)

## PICO Space Pro 实机演示

[![MR 徒手拆车与 VR 雪山试驾，点击观看 B 站实机演示](screenshots/mr-vr.png)](https://www.bilibili.com/video/BV1Z71CzUEeh/)

[▶ PICO Space Pro实战! 卧室徒手拆车，开上雪山 | AI+UE5、眼动追踪](https://www.bilibili.com/video/BV1Z71CzUEeh/)

## 新特性

**[眼动追踪] [手势追踪] [MR／VR 切换] [车辆拆解] [沉浸式试驾] [内置AI讲解]**

## 功能图览

### 看车与选配

<table>
  <tr>
    <td width="50%" align="center"><img src="screenshots/showroom.jpg" width="100%" alt="在虚拟展厅看车"></td>
    <td width="50%" align="center"><img src="screenshots/mr-scale.jpg" width="100%" alt="把车摆进真实房间"></td>
  </tr>
  <tr>
    <td align="center"><strong>在虚拟展厅看车</strong><br>在盐湖展厅观察奥迪 A5 的车身线条。</td>
    <td align="center"><strong>把车摆进真实房间</strong><br>双手捏住展车，拉开或合拢来调整大小。</td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="screenshots/wheels.jpg" width="100%" alt="近看轮毂"></td>
    <td width="50%" align="center"><img src="screenshots/interior.jpg" width="100%" alt="从车内看配色"></td>
  </tr>
  <tr>
    <td align="center"><strong>近看轮毂</strong><br>切到轮毂视角，对照轮圈造型挑选款式。</td>
    <td align="center"><strong>从车内看配色</strong><br>转向副驾，看看座椅皮革和仪表台饰条的搭配。</td>
  </tr>
</table>

### 拆解与试驾准备

<table>
  <tr>
    <td width="50%" align="center"><img src="screenshots/mr-disassembly.jpeg" width="100%" alt="在真实房间里拆车"></td>
    <td width="50%" align="center"><img src="screenshots/guide.jpg" width="100%" alt="听内置 AI 讲解"></td>
  </tr>
  <tr>
    <td align="center"><strong>在真实房间里拆车</strong><br>展开车门、座椅和车顶，观察各部件的位置。</td>
    <td align="center"><strong>听内置 AI 讲解</strong><br>选中高亮的座椅，点「听内置讲解」了解这个部件。</td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="screenshots/cockpit.jpg" width="100%" alt="坐进奥迪 A5 主驾"></td>
    <td width="50%" align="center"><img src="screenshots/route.jpg" width="100%" alt="选择试驾路线"></td>
  </tr>
  <tr>
    <td align="center"><strong>坐进奥迪 A5 主驾</strong><br>看看方向盘和仪表的位置，试着操作车门和车窗。</td>
    <td align="center"><strong>选择试驾路线</strong><br>打开地图，挑一条从展厅出发的公路。</td>
  </tr>
</table>

### 沉浸式试驾 · 雷雨与暴雪

![奥迪 A5 主驾视角，雨滴挂在前挡风玻璃上，闪电照亮山路弯道](screenshots/rain-lightning.jpg)

<p align="center"><strong>雷雨中的山路</strong><br>雨滴挂满前挡玻璃。迎面一辆车驶来，闪电划过弯道上空。</p>

![暴雪覆盖前挡风玻璃，雨刷扫开积雪，露出前方车道](screenshots/snow-wipers.jpg)

<p align="center"><strong>雨刷扫开积雪的一瞬间</strong><br>雪花越积越密，雨刷划过，前方的车道线又露了出来。</p>

### 天气与车机

<table>
  <tr>
    <td width="50%" align="center"><img src="screenshots/weather.jpg" width="100%" alt="在座舱里换天气"></td>
    <td width="50%" align="center"><img src="screenshots/snow-drive.png" width="100%" alt="雪天驶向山间隧道"></td>
  </tr>
  <tr>
    <td align="center"><strong>在座舱里换天气</strong><br>看向天气面板，轻捏即可切换 13 种天气。</td>
    <td align="center"><strong>雪天驶向山间隧道</strong><br>握住方向盘，沿着车道驶向隧道入口。</td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="screenshots/navigation.jpg" width="100%" alt="跟着中控导航走"></td>
    <td width="50%" align="center"><img src="screenshots/music.jpg" width="100%" alt="给旅程换一首歌"></td>
  </tr>
  <tr>
    <td align="center"><strong>跟着中控导航走</strong><br>在「总览」查看当前道路、前方提示和剩余距离。</td>
    <td align="center"><strong>给旅程换一首歌</strong><br>切到「媒体」，用手势暂停、播放或切到下一首。</td>
  </tr>
</table>

### 公路驾驶与终点

<table>
  <tr>
    <td width="50%" align="center"><img src="screenshots/traffic.jpg" width="100%" alt="公路上的奥迪 A5 与对向车辆"></td>
    <td width="50%" align="center"><img src="screenshots/sport.jpg" width="100%" alt="体验运动模式"></td>
  </tr>
  <tr>
    <td align="center"><strong>公路上的来车</strong><br>进入试驾路线，在车外观察车道和来往车辆。</td>
    <td align="center"><strong>体验运动模式</strong><br>沿山路转向，观察仪表上的挡位和实时车速。</td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="screenshots/collision.jpg" width="100%" alt="碰撞与恢复"></td>
    <td width="50%" align="center"><img src="screenshots/arrival.jpg" width="100%" alt="查看本次试驾成绩"></td>
  </tr>
  <tr>
    <td align="center"><strong>碰撞与恢复</strong><br>发生严重碰撞后，前挡玻璃出现裂纹，系统提供恢复选项。</td>
    <td align="center"><strong>查看本次试驾成绩</strong><br>到达终点后，查看行驶里程、试驾用时和最高时速。</td>
  </tr>
</table>

## 操作教程

### 第一次进入展厅

启用头显的手部追踪，把双手放在头显能看到的位置。**看向右上方「展开菜单」，用拇指和食指轻捏一下并松开。** 选按钮、换颜色和切换模式都可以用这个动作。

- **MR 透视**。在 VR 展厅里点「透视」，就能在真实房间里看车。出现放置提示时，看向空旷地面并捏合确认。单手捏住并拖动可移动展车，双手捏住可缩放与旋转。
- **VR 沉浸**。在 MR 模式里点「沉浸」，回到虚拟展厅。试驾地图和天气面板在 VR 模式中使用。

- **窗口管理**。拖动面板调整位置。找不到面板时，打开「更多」并选「窗口归位」。这里还可以切换静音。

### MR增强拆车、更换外饰、AI讲解

1. 打开「选配」，在「外观」或「内饰」里更换车漆、轮毂、饰条、皮革和座椅款式。想保留下次使用的搭配，进入「已存方案」，点「保存当前方案」。再次进入应用后，可在同一面板载入。
2. 在奥迪 A5 展车旁打开「拆解」，可以查看 12 个总成。先选一个车轮。看向零件并保持捏合，就能拖动查看轮胎、轮毂、制动盘和卡钳。细看单个部件时，点「仅看选中」。
3. 选中部件后点「讲解零件」，再点「听内置讲解」，即可播放语音。看完点「一键还原」，车辆复原后可以继续操作车门、车顶或前往试驾。
4. 想看另一款车，在「车辆」面板的「车型对比」中切换。小米 YU7 可静态看车，**道路试驾使用奥迪 A5**。

### 车身与座舱交互

- **8 个视角**。从「视角」选择车外、侧面、正面、轮毂、车尾、驾驶位、副驾位或座舱。
- **车身操作**。退出拆解并停车挂 P 挡，打开「车辆」操作两侧车门、敞篷车顶和后备厢。等车顶停稳后再开后备厢。
- **座舱操作**。在座舱内捏合门把手开关车门，按车窗键升降两侧车窗，按方向盘中央鸣笛。还可以调节座椅位置。
- **零件观察**。整车拆解包含前围、左右车门、前挡玻璃、敞篷车顶、后围、仪表中控、座椅和四个车轮。点「显示全部」可从单独观察回到完整拆解视图。

### 沉浸式车辆试驾

1. **选路线**。切到 VR「沉浸」模式，在「地图」里选择「盐湖试驾公路」「山间观景公路」或「滨海小镇」。
2. **模拟真实点火**。坐进奥迪 A5 主驾，在 **P** 挡用食指按下座舱的启动键。听到点火声、中控大屏点亮后，看向挡杆上方的 **P / R / N / D**，轻捏选择 **D** 挡起步。也可以用手推拉挡杆换挡。
3. **转向、加速与刹车**。握住虚拟方向盘并转动来转向。右手保持握持，用拇指和食指捏合加速。需要刹车时，松开右手的加速捏合，左手握着方向盘并捏合。
4. **切换天气**。打开座舱菜单里的「天气」面板，可选择 **晴朗、多云、厚云、阴天、雾天、小雨、雨天、雷阵雨、小雪、雪天、暴雪、浮尘、沙尘暴**。
5. **操作中控大屏**。看向中控屏按钮，捏合确认。打开「总览」可查看当前试驾路线、车辆位置、限速、前方道路提示和剩余距离。切到「媒体」，可以播放或暂停车载音乐，或点「下一首」切换曲目。
6. **结束试驾**。先刹停并挂 **P** 挡，再从座舱菜单选择「结束试驾」。抵达终点后也可以点「返回展厅」。

### 挡位与驾驶模式

P 为驻车，R 为倒车，N 为空挡，D 为前进。停车换挡时，等车辆停稳后再操作。停车挂 P 挡后，再按启动键即可熄火。

| 模式 | 最高时速 |
| --- | ---: |
| 舒适 | 70 km/h |
| 标准 | 90 km/h |
| 运动 | 110 km/h |

### 沿途会遇到什么

- **盐湖试驾公路**有长直道和观景停车区。**山间观景公路**有连续弯道和隧道。**滨海小镇**沿途可以看到海岸、街区和路口。
- **导航与天气**。车机提示弯道、隧道、路口和偏离路线。切换雷阵雨可以观察闪电、听雷声，雨雪天气下还可以看到挡风玻璃上的变化。
- **碰撞反馈**。与对向车辆发生剐蹭或碰撞时，车辆会自动制动并开启双闪。根据提示选择「一键回正继续开」或「返回起点重开」。
- **终点统计**。查看里程、用时和最高时速，再选「下车赏车」「换条路线」「重新试驾」或「返回展厅」。

### 操作提示

如果捏合没有响应，先松开手，把手移回头显前方，再看准按钮轻捏一次。车辆无法起步时，检查是否已结束拆解、已点火、挂在 **D** 挡，并且手还握着方向盘。

## 安装到头显

1. 从 [GitHub Release](https://github.com/UnrealXu/PICO-Car-Simulator-Downloads/releases/tag/2.75-179) 下载 `CarProject-CN-2.75-179.apk`。
2. 如果用电脑安装，在头显上启用开发者模式和 USB 调试，用可传数据的 USB 线连接电脑，并在头显里允许 USB 调试。电脑端安装 Android Platform Tools，在 APK 所在目录运行以下命令。

   ```sh
   adb devices
   adb install -r CarProject-CN-2.75-179.apk
   ```

3. 安装完成后，在头显的应用库里打开「汽车模拟驾驶」。如果列表有应用来源筛选，查看「未知来源」或「未验证应用」。

## 安装包校验

`SHA-256  2ba89143c981d144fc73f0c89ec94f622a470c2b4bc61630ee01a5b7ce16f83c`

## 源码与二次开发

想了解从 MR 展车到 VR 试驾的实现，可以从以下模块开始。

| 功能 | 源码入口 |
| --- | --- |
| 展厅交互、眼动与手势 | [展厅](Source/CarProject/Private/CarShowroomVR.cpp) · [空间配置器](Source/CarProject/Private/CarSpatialConfigurator.cpp) |
| MR 车辆展示与零部件拆解 | [MR 车辆](Source/CarProject/Private/CarMRVehicle.cpp) · [拆解逻辑](Source/CarProject/Private/CarExplodedView.cpp) |
| 驾驶与座舱 | [驾驶控制](Source/CarProject/Private/CarVRDrive.cpp) · [驾驶舱](Source/CarProject/Private/CarVRCabin.cpp) · [车机](Source/CarProject/Private/CarInfotainment.cpp) |
| 道路、导航与环境 | [地图](Source/CarProject/Private/CarDriveMap.cpp) · [天气](Source/CarProject/Private/CarPicoWeather.cpp) |
| AI 讲解 | [客户端](Source/CarProject/Private/CarGuide.cpp) · [本地网关](Scripts/CarGuideGateway.py) |
| Android XR 扩展 | [CarProjectXR](Source/CarProjectXR/Private/CarProjectXR.cpp) |

本次公开了 C++ 源码、开发脚本、工程配置和部分轻量资源。**仓库不含完整车型、关卡、高清纹理和部分外部依赖，单独克隆后无法直接打包出参赛 APK。** 开发环境和资源依赖见[开发指南](Docs/Development.md)。体验完整作品请使用上方的 APK 下载入口。

## 开源与商业合作

本项目原创源代码采用 [Apache License 2.0](LICENSE) 开源协议，欢迎开发者学习、交流与二次开发。

如您计划将本项目应用于汽车数字展厅、商业 VR 体验、汽车品牌展示、企业级 XR 应用或其他商业场景，欢迎提前联系作者，共同探讨技术合作、定制开发及技术支持。

**联系作者**　[UnrealXu](https://github.com/UnrealXu)

商业合作邀请不构成使用开源代码的附加条件。上述代码许可不涵盖 `Content/` 资源、截图及已发布的 APK。Unreal Engine、PICO SDK 和其他第三方内容按各自许可使用。

Copyright © 2026 UnrealXu
