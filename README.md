<p align="center">
  <img src="assets/brand/dumpling-go-readme-banner.svg" width="900" alt="饺子游品牌图。原创金色餃字护符，圆形翻译挂件与双向语音链路">
</p>

<div align="center">
  <h1>饺子游 · Dumpling Go</h1>
  <p><strong>说一句，在挂件上看两种语言，听到译文。</strong></p>
  <p>普通话 ↔ 英语、日语、韩语 · 1.75 英寸圆形 AMOLED · iPhone / Android</p>
  <p>
    <a href="#下载与安装"><strong>下载与安装</strong></a> ·
    <a href="#圆屏界面">圆屏界面</a> ·
    <a href="#系统架构">系统架构</a> ·
    <a href="#样机实拍">样机实拍</a> ·
    <a href="#测试记录">测试记录</a>
  </p>
  <p>
    <a href="https://github.com/alvin-whn/dumpling-go/actions/workflows/firmware.yml"><img src="https://github.com/alvin-whn/dumpling-go/actions/workflows/firmware.yml/badge.svg?branch=main" alt="Firmware CI"></a>
    <a href="https://github.com/alvin-whn/dumpling-go/actions/workflows/ios.yml"><img src="https://github.com/alvin-whn/dumpling-go/actions/workflows/ios.yml/badge.svg?branch=main" alt="iOS CI"></a>
    <a href="https://github.com/alvin-whn/dumpling-go/actions/workflows/android.yml"><img src="https://github.com/alvin-whn/dumpling-go/actions/workflows/android.yml/badge.svg?branch=main" alt="Android CI"></a>
  </p>
</div>

## 下载与安装

| 安装入口 | 版本与要求 |
| --- | --- |
| **[下载 1.75C 固件 ZIP](https://github.com/alvin-whn/dumpling-go/releases/download/v0.1.0-dev.15/dumpling-go-175c-v0.1.0-dev.15.zip)** · [校验及发行说明](https://github.com/alvin-whn/dumpling-go/releases/tag/v0.1.0-dev.15) | **v0.1.0-dev.15** · 微雪 1.75C，SKU 33691 或 33692 |
| **[iPhone 真机安装](#2-安装-iphone-app)** · [Mac 模拟器包](https://github.com/alvin-whn/dumpling-go/releases/download/mobile-v0.1.0-beta.1/dumpling-go-ios-simulator.zip) | **iOS 18+** · 真机需开发者签名，公开安装包待发布 |
| **[下载 Android APK](https://github.com/alvin-whn/dumpling-go/releases/download/mobile-v0.1.0-beta.1/dumpling-go-android-v0.1.0-beta.1.apk)** · [SHA-256](https://github.com/alvin-whn/dumpling-go/releases/download/mobile-v0.1.0-beta.1/SHA256SUMS-android.txt) | **v0.1.0-beta.1** · Android 13+，签名测试版 |

### 1. 刷写 1.75C 挂件固件

1. 核对型号为 **Waveshare ESP32-S3-Touch-AMOLED-1.75C**，使用支持数据传输的 USB-C 线连接挂件，确认串口。首次刷写前，按 [固件指南](firmware/README.md#刷写合并固件) 备份出厂镜像。
2. 解压刷机包。Windows PowerShell 使用 `Get-FileHash .\dumpling-go-175c.bin -Algorithm SHA256`，把结果与包内 `SHA256SUMS` 比对。
3. 在解压目录执行以下命令。将 `COM5` 换成你设备的端口。合并镜像的写入起始地址是 `0x0`。

   ```powershell
   python -m pip install esptool==4.11.0
   python -m esptool --chip esp32s3 --port COM5 --baud 460800 write_flash 0x0 dumpling-go-175c.bin
   ```

4. 重启后确认开机动画和语言首页。进「设置」试录一段语音，再分别试听回放和测试音。

[查看备份、BOOT 下载模式与恢复出厂步骤](firmware/README.md#刷写合并固件)

### 2. 安装 iPhone App

1. 在 Mac 用 Xcode 打开 `ios/DumplingGo.xcodeproj`，在 **Signing & Capabilities** 选择有权限的签名团队，选择连接的 iPhone，构建并安装。模拟器 ZIP 用于 Mac 上的 iPhone 模拟器。
2. 打开 App，在「翻译」页选语对，点「准备语言包」。先用一小段文字确认翻译可用。
3. 在「设备」页搜索 **Dumpling Go**。手机和挂件显示的六位数字一致时，在两端分别确认。根据 iPhone 提示授权蓝牙和语音识别。
4. 保持 App 在前台，在挂件点「实时翻译」试说一句。需要听挂件播报时，在手机「设备」页打开「挂件播报译文」。

[查看 iPhone 源码、Xcode 构建与真机操作](ios/README.md) · [从 Windows 准备真机测试包](ios/README.md#windows-准备真机测试包)

### 3. 安装 Android App

1. 从上表下载 APK 和校验文件。核对 SHA-256，在手机打开 APK，按系统提示为当前安装来源授权并安装。
2. 打开 App，在「翻译」页准备离线语言包。在「设备」页允许附近设备权限，搜索 **Dumpling Go** 并比对六位数字后配对。
3. 手机离线文字译文显示在 App。需要把挂件会话的译文回送圆屏时，进入「设备 → 翻译服务与隐私」，配置并核验兼容的 HTTPS 服务。自动发言方向还需 Android 14+ 和兼容的端上语音服务。

[查看 Android 构建、签名包与服务配置](android/README.md)

## 圆屏界面

<p align="center">
  <a href="assets/brand/jiaoziyou-boot.gif"><img src="assets/brand/jiaoziyou-boot.gif" width="30%" alt="开机动画，青玉和金色弧光点亮餃字护符"></a>
  <a href="docs/media/pendant-v015/home.png"><img src="docs/media/pendant-v015/home.png" width="30%" alt="语言首页，显示中文、外语、语言互换及实时翻译"></a>
  <a href="docs/media/pendant-v015/settings-overview.png"><img src="docs/media/pendant-v015/settings-overview.png" width="30%" alt="设备设置，七项彩色圆形操作入口"></a>
</p>
<p align="center"><strong>护符开机</strong> · <strong>语言首页</strong> · <strong>设备设置</strong></p>

约 2.1 秒的开机动画可点按跳过。音量、麦克风增益和亮度通过贴近屏幕边缘的粗圆环调节，松手保存。「关于」包含项目链接、出品署名与硬件致谢。

[音量圆环](docs/media/pendant-v015/audio-volume.png) · [本地录播](docs/media/pendant-v015/record-local-test.png) · [关于](docs/media/pendant-v015/about.png)

## 挂件对话

选好语对，点「实时翻译」。一轮对话处理一句话，对方接着说时，兼容的手机可判断当前选定语对中的发言方向。

<a href="docs/media/pendant-v015/translation-stages.png"><img src="docs/media/pendant-v015/translation-stages.png" width="100%" alt="圆屏显示聆听、翻译与播报三个阶段。播报阶段同时显示英文原文 Where is the station? 和译文 车站在哪里？"></a>

1. **聆听**。检测到句末停顿后自动结束，也可以点「结束录音」。
2. **翻译**。手机识别和翻译整句，原文与译文一起回到圆屏。
3. **播报**。按手机设置朗读目标语，屏幕保留两种文字。

以上圆屏图由 dev.15 固件界面渲染。翻译图使用示例台词，点图可查看原尺寸。

## 手机端

<p align="center">
  <a href="docs/media/ios-conversation-light.png"><img src="docs/media/ios-conversation-light.png" width="28%" alt="iPhone 模拟器浅色翻译界面，包含语对、文字输入和译文"></a>
  <a href="docs/media/ios-device-dark.png"><img src="docs/media/ios-device-dark.png" width="28%" alt="iPhone 模拟器深色设备界面，包含搜索、配对和播报设置"></a>
</p>

上图为 iPhone 模拟器界面。Android 默认提供 ML Kit 离线文字翻译，也可接入兼容的自建 HTTPS 服务，将挂件会话的译文与可用播报音频回传圆屏。 [iPhone 指南](ios/README.md) · [Android 指南](android/README.md) · [隐私说明](docs/privacy.md)

## 系统架构

挂件负责收音、字幕显示与播报。手机负责识别、翻译与语音合成。两端使用 BLE 连接，每轮先回传双语文字，随后按设置回传播报音频。

```mermaid
flowchart LR
    Capture["挂件 · 录音"] -->|"BLE · 16 kHz IMA ADPCM"| Phone["手机 · 识别、翻译、合成"]
    Phone -->|"BLE · 原文与译文"| Screen["挂件 · AMOLED 字幕"]
    Phone -.->|"BLE · 可选目标语音频"| Speaker["挂件 · 扬声器"]
```

| 层 | 技术与职责 | 入口 |
| --- | --- | --- |
| 固件 | ESP-IDF、Waveshare 板级支持、LVGL 9、NimBLE。驱动 466 × 466 圆屏、触控、音频与电源。 | [固件组件](firmware/README.md) · [圆屏与字库](firmware/components/jz_ui/README.md) |
| BLE | 双端六位数字核对、加密链路、能力协商、音频分片和单句会话。断连时结束当前回合。 | [GATT 与消息规范](docs/ble-protocol.md) |
| iPhone | SwiftUI、Core Bluetooth、Apple Speech、Translation 和 AVFAudio。 | [iOS 源码与构建](ios/README.md) |
| Android | Kotlin、系统 BLE、语音识别与 TTS、ML Kit。挂件会话的翻译回传可接入自建服务。 | [Android 源码与构建](android/README.md) |

[架构、会话状态与故障恢复](docs/architecture.md) · [参与开发](CONTRIBUTING.md)

## 样机实拍

样机使用微雪 ESP32-S3-Touch-AMOLED-1.75C。照片展示原包装、圆屏设备和配件，单据个人信息已打码。

<p align="center">
  <a href="docs/media/pendant-v015/waveshare-package.jpg"><img src="docs/media/pendant-v015/waveshare-package.jpg" width="53%" alt="微雪硬件原包装实拍"></a>
  <a href="docs/media/pendant-v015/waveshare-unboxing.jpg"><img src="docs/media/pendant-v015/waveshare-unboxing.jpg" width="29%" alt="开箱后的圆屏设备、配件和已打码单据实拍"></a>
</p>

<details>
<summary>查看概念渲染、历史界面和参赛素材</summary>

| 外观概念渲染 | 早期圆屏界面渲染 |
| :---: | :---: |
| <img src="docs/media/waveshare-dumpling-go-cover.jpg" width="360" alt="微雪投稿使用的随身翻译挂件外观概念渲染"> | <img src="docs/media/waveshare-dumpling-go-round-ui.jpg" width="360" alt="微雪投稿使用的早期圆屏界面渲染"> |

[历版界面总览](docs/media/host-ui-preview-contact.png) · [中英示例](docs/media/host-ui-preview-chat-sample-en.png) · [中日示例](docs/media/host-ui-preview-chat-sample-ja.png) · [中韩示例](docs/media/host-ui-preview-chat-sample-ko.png) · [自动方向](docs/media/host-ui-preview-chat-automatic.png) · [数字比对配对](docs/media/host-ui-preview-pairing.png)

[参赛视频素材索引与拍摄说明](docs/demo-video.md)

</details>

## 测试记录

| 环境 | 已核验与待核验 |
| --- | --- |
| **Waveshare 1.75C 样机** | 2026 年 12 月 3 日完成 dev.15 应用分区写入校验。串口确认版本、启动和 BLE 广播，启动音频故障计数为 0。早期版本已在板上验证板载麦克风采集人声并由板载扬声器回放。 |
| **固件主机与 CI** | dev.15 的圆屏交互与长时回归通过，覆盖点按跳过、配对状态、显示重建和模拟计时回绕。 |
| **手机与挂件联调** | iPhone 真机的整句识别、字幕回传及板载播报待完成端到端实测。 |

[固件逐版记录](CHANGELOG.md) · [样机验收记录](firmware/README.md#真机验收记录) · [dev.15 构建记录](https://github.com/alvin-whn/dumpling-go/actions/runs/47082171791) · [报告问题](https://github.com/alvin-whn/dumpling-go/issues/new)

## 出品与许可

**ALVIN EDGE CLOUD 出品。** 感谢 Espressif 乐鑫提供 ESP32-S3 平台，感谢微雪 Waveshare 提供 1.75C 开发板和板级资料。 [出品方网站](https://alvin-whn.top)

代码和技术文档采用 [Apache License 2.0](LICENSE)。品牌图稿及出品标识的权利由出品方保留。Copyright © 2026 ALVIN EDGE CLOUD. All Rights Reserved.
