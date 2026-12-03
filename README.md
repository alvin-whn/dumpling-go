<div align="center">
  <img src="assets/brand/jiaoziyou-mark.png" alt="饺子游标识。金色挂绳、青玉圆章与手绘餃字" width="122">
  <h1>饺子游 · Dumpling Go</h1>
  <p>一枚能听、能显示双语字幕、也能播报译文的随身翻译挂件。</p>
  <p><strong>普通话 ↔ 英语 / 日语 / 韩语</strong> · 1.75 英寸圆形 AMOLED · iPhone / Android 伴侣 App</p>
  <p>
    <a href="#圆屏界面">圆屏界面</a> ·
    <a href="#挂件对话">对话流程</a> ·
    <a href="#下载与安装">下载与安装</a> ·
    <a href="#样机实拍">样机实拍</a> · <a href="#测试记录">测试记录</a>
  </p>
</div>

## 圆屏界面

**目前样机运行 v0.1.0-dev.15。** 开机时，金色和青玉色弧光点亮「餃」护符。约 2.1 秒后，徽章缩入首页顶部，轻点屏幕可跳过过场。首页直接选择语言和起始方向，「关于」收录项目链接、许可证和硬件致谢。

| 开机动画 | 语言首页 | 关于 |
| :---: | :---: | :---: |
| <img src="assets/brand/jiaoziyou-boot.gif" width="240" alt="开机动画，双弧点亮护符，徽章随后缩入首页"> | <img src="docs/media/pendant-v015/home.png" width="240" alt="挂件首页，包含中文、外语、互换及实时翻译按钮"> | <img src="docs/media/pendant-v015/about.png" width="240" alt="关于页，显示 ESP32-S3、微雪 Waveshare 与出品方致谢"> |
| 点按可跳过 | 选择英语、日语或韩语 | 出品、项目与硬件信息 |

圆屏图均由对应固件的 LVGL 界面渲染。录音和翻译图使用示例状态及台词，实物核验项目见 [测试记录](#测试记录)。

## 挂件对话

**中文字幕按句显示。** 说中文时，中文位于原文栏。说外语时，中文位于译文栏。手机连接就绪后，在挂件首页点「实时翻译」，进入对话页并开始收音。

| ① 正在聆听 | ② 正在翻译 | ③ 正在播报 |
| :---: | :---: | :---: |
| <img src="docs/media/pendant-v015/translation-listening.png" width="240" alt="聆听阶段，字幕区为空，底部可以手动结束录音"> | <img src="docs/media/pendant-v015/translation-processing.png" width="240" alt="整句提交手机处理，圆屏显示正在翻译"> | <img src="docs/media/pendant-v015/translation-speaking.png" width="240" alt="播报阶段并列保留英文原文 Where is the station? 和中文译文 车站在哪里？"> |

1. **说一句。** 圆屏显示「正在聆听」。检测到句末停顿后自动结束，也可以点「结束录音」。收音阶段字幕区暂空。
2. **等译文。** 音频经蓝牙传到手机。手机完成整句识别与翻译后，挂件同时显示原文和译文。长句可在手机上看全文。
3. **听并接着说。** 手机开启挂件播报后，挂件读出目标语译文，屏幕同时保留两种文字。播报结束后可重播，也可以开始下一轮。

在支持自动方向的手机上，双方可以轮流说话，手机在选定语对内判断发言语言。也可手动选择「说中文」或目标语言。初次使用先在手机准备语言包，保持 App 在前台。

[打开三阶段原尺寸合图](docs/media/pendant-v015/translation-stages.png) · [BLE 会话与数据格式](docs/ble-protocol.md)

## 设备设置

挂件可以离线试录和回放，并播放内置测试音。设置页还可以调节扬声器音量、麦克风增益、屏幕亮度、自动熄屏时间，并向已连接的手机请求校时。音量、增益和亮度使用圆环调节，松手保存。

| 设置总览 | 扬声器音量 | 本地录播测试 |
| :---: | :---: | :---: |
| <img src="docs/media/pendant-v015/settings-overview.png" width="240" alt="当前固件的七项圆屏设置入口"> | <img src="docs/media/pendant-v015/audio-volume.png" width="240" alt="扬声器音量页，粗圆环和中央百分比"> | <img src="docs/media/pendant-v015/record-local-test.png" width="240" alt="本地试录时显示倒计时与结束按钮"> |
| 音频、亮度、校时和关于 | 沿环拖动，松手保存 | 使用板载麦克风和扬声器自检 |

## 手机端

在手机上准备语言包、与挂件进行六位数字比对配对，并设置是否在挂件上播报译文。手机端也可以直接输入文字翻译。

| iPhone · 翻译页 | iPhone · 设备页 |
| :---: | :---: |
| <img src="docs/media/ios-conversation-light.png" width="210" alt="iPhone 模拟器浅色翻译页"> | <img src="docs/media/ios-device-dark.png" width="210" alt="iPhone 模拟器深色设备管理页"> |
| 语对、输入文字与译文 | 搜索、配对与挂件播报设置 |

上图来自 iPhone 模拟器。Android 的手机端离线文字翻译结果在手机上查看。使用自建兼容 HTTPS 服务时，Android 可把挂件会话的译文和可用的目标语音频回送到设备。[iPhone 指南](ios/README.md) · [Android 指南](android/README.md) · [隐私说明](docs/privacy.md)

## 下载与安装

| 平台 | 版本与下载 |
| --- | --- |
| 挂件固件 | **Waveshare ESP32-S3-Touch-AMOLED-1.75C**，适用 SKU 33691、33692。[下载 v0.1.0-dev.15 固件](https://github.com/alvin-whn/dumpling-go/actions/runs/47082171791/artifacts/15707107662)（下载工件需登录 GitHub） · [固件指南](firmware/README.md) |
| iPhone App | **iOS 18 或以上**。真机需要使用开发者团队签名安装。[iPhone 指南](ios/README.md) · [Mac 模拟器包](https://github.com/alvin-whn/dumpling-go/releases/download/mobile-v0.1.0-beta.1/dumpling-go-ios-simulator.zip) |
| Android App | **Android 13 或以上**。[带签名的测试 APK 与校验文件](https://github.com/alvin-whn/dumpling-go/releases/tag/mobile-v0.1.0-beta.1)。自动方向还需要 Android 14 或以上及兼容的端上语音服务。 |

### 1. 刷写 1.75C 挂件固件

1. 核对板卡型号，用数据 USB-C 线连接电脑，确认串口。
2. 下载并解压固件工件，按 `SHA256SUMS` 核对合并镜像 `dumpling-go-175c.bin`。按 [刷写指南](firmware/README.md#刷写合并固件) 操作，首次刷写前可保留出厂镜像。
3. 重启后确认开机动画和语言首页。进入「设置」，分别试录、回放和播放测试音。

### 2. 安装 iPhone App

1. 在 Mac 用 Xcode 打开 `ios/DumplingGo.xcodeproj`，选择自己的签名团队和实际 iPhone，构建并安装。
2. 在「翻译」页选语对，点「准备语言包」。先输入一段文字，确认当前语对可以翻译。
3. 在「设备」页搜索 **Dumpling Go**，核对手机和挂件上的六位数字后分别确认。根据 iPhone 提示授权蓝牙与语音识别。

[签名、模拟器与真机操作](ios/README.md)

### 3. 安装 Android App

1. 下载发布页的签名 APK，核对校验文件，安装并打开。
2. 在「翻译」页准备离线语言包，在「设备」页允许附近设备权限并与挂件配对。
3. 根据需要启用设备语音处理。需要把挂件会话的译文回送到圆屏时，在设备页配置并核验兼容的 HTTPS 服务。

[Android 构建与服务配置](android/README.md)

## 样机实拍

饺子游样机基于微雪 ESP32-S3-Touch-AMOLED-1.75C。下图展示开发板原包装与开箱后的圆屏、挂绳和电池。单据上的个人信息已打码。

| 微雪外盒 | 开箱与配件 |
| :---: | :---: |
| <img src="docs/media/pendant-v015/waveshare-package.jpg" width="384" alt="微雪硬件外盒的实物照片"> | <img src="docs/media/pendant-v015/waveshare-unboxing.jpg" width="216" alt="开箱后的圆屏样机、配件与已打码的单据"> |

## 测试记录

| 验证环境 | 已核对内容 |
| --- | --- |
| **微雪 1.75C 样机** | 2026 年 12 月 3 日，写入 dev.15 应用分区后校验成功。串口确认固件版本、正常启动、BLE 广播就绪及启动音频故障计数为 0。早期固件也已在样机上验证板载麦克风采集人声及板载扬声器回放。 |
| **主机和 CI** | dev.15 的圆屏交互和长时回归通过，覆盖点按跳过、配对状态、显示重建及模拟计时回绕。开机、首页、设置、收音、翻译、播报和关于图均为固件界面渲染。 |
| **手机与挂件联调** | 收音、字幕和播报图展示已实现的界面状态。iPhone 装机后的整句翻译、字幕回传和板载播报联调待记录。 |

[逐版记录](CHANGELOG.md) · [样机验收记录](firmware/README.md#真机验收记录) · [dev.15 CI](https://github.com/alvin-whn/dumpling-go/actions/runs/47082171791)

<details>
<summary>外观概念图、历史界面与示例画面</summary>

下图为微雪投稿所用的外观和界面概念渲染。

| 外观构想 | 早期圆屏界面构想 |
| :---: | :---: |
| <img src="docs/media/waveshare-dumpling-go-cover.jpg" width="360" alt="随身翻译挂件外观概念图"> | <img src="docs/media/waveshare-dumpling-go-round-ui.jpg" width="360" alt="早期圆屏交互概念图"> |

**历版圆屏**　[完整图集](docs/media/host-ui-preview-contact.png) · [启动](docs/media/host-ui-preview-startup.png) · [首页](docs/media/host-ui-preview-home.png) · [出品](docs/media/host-ui-preview-producer.png) · [设置](docs/media/host-ui-preview-settings.png) · [录播](docs/media/host-ui-preview-test-recording.png)

**会话与配对样例**　[中英](docs/media/host-ui-preview-chat-sample-en.png) · [中日](docs/media/host-ui-preview-chat-sample-ja.png) · [中韩](docs/media/host-ui-preview-chat-sample-ko.png) · [自动方向](docs/media/host-ui-preview-chat-automatic.png) · [六位配对](docs/media/host-ui-preview-pairing.png)

[素材来源与拍摄说明](docs/demo-video.md)

</details>

## 系统架构

| 端 | 负责的工作 |
| --- | --- |
| **ESP32-S3 挂件** | 466 × 466 AMOLED、触控、麦克风、扬声器与电源管理。使用 ESP-IDF、微雪板级支持包、LVGL 9 和 NimBLE。 |
| **iPhone** | SwiftUI 界面、Core Bluetooth 连接、Apple Speech 识别、Translation 翻译以及 AVFAudio 语音合成。 |
| **Android** | 系统 BLE、语音识别与 TTS。手机端文字翻译使用 ML Kit，挂件会话可选接入自建翻译服务。 |

音频上行使用 16 kHz 单声道音频和 IMA ADPCM 压缩。手机完成识别、翻译后先回传文字，再准备可选的语音。会话按句交替收音与播报，断开连接时结束当前回合。

[固件组件](firmware/README.md) · [圆屏与字库](firmware/components/jz_ui/README.md) · [BLE 协议](docs/ble-protocol.md)

## 出品与许可

**ALVIN EDGE CLOUD 出品。** 感谢 **Espressif 乐鑫**提供 ESP32-S3 平台，感谢**微雪 Waveshare**提供 1.75C 开发板和板级资料。

项目代码和技术文档采用 [Apache License 2.0](LICENSE)。品牌图稿及出品标识的权利由出品方保留。Copyright © 2026 ALVIN EDGE CLOUD. All Rights Reserved.
