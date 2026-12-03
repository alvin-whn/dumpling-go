<div align="center">
  <img src="assets/brand/jiaoziyou-mark.png" alt="饺子游主标。手绘繁体餃字、饺子褶边、金色挂绳和青玉圆章" width="208">
  <h1>饺子游 · Dumpling Go</h1>
  <p>用圆屏挂件说话、看译文和听播报的随身翻译器。</p>
  <p>
    <a href="https://github.com/alvin-whn/dumpling-go/actions/runs/47040736516/artifacts/15687823883">下载 dev.9 测试固件</a> ·
    <a href="https://github.com/alvin-whn/dumpling-go/releases/download/mobile-v0.1.0-beta.1/dumpling-go-android-v0.1.0-beta.1.apk">下载 Android APK</a> ·
    <a href="#2-安装-iphone-app">iPhone 安装</a> ·
    <a href="#下载与安装">详细教程</a>
  </p>
</div>

各版本的修改原因、验证结果和待测项目见 [版本记录](CHANGELOG.md)。下载区保留已发布的安装包，新版源码的验证状态以版本记录为准。

## 下载与安装

| 平台 | 文件与要求 |
| --- | --- |
| 挂件固件 | Waveshare ESP32-S3-Touch-AMOLED-1.75C（SKU 33691 或 33692）。[下载 v0.1.0-dev.9 测试包](https://github.com/alvin-whn/dumpling-go/actions/runs/47040736516/artifacts/15687823883)（需登录 GitHub） · [下载 v0.1.0-dev.6 预发行包](https://github.com/alvin-whn/dumpling-go/releases/download/v0.1.0-dev.6/dumpling-go-175c-v0.1.0-dev.6.zip) · [真机验收记录](firmware/README.md#真机验收记录) |
| iPhone App | iOS 18 或以上。可使用下文的 Xcode 真机安装方法，或 [下载 Mac 模拟器包](https://github.com/alvin-whn/dumpling-go/releases/download/mobile-v0.1.0-beta.1/dumpling-go-ios-simulator.zip)。公开 iPhone 安装链接由 Apple TestFlight 或 App Store 提供，发布后会在 Releases 标明。 |
| Android App | Android 13 或以上。从 [手机端发布页](https://github.com/alvin-whn/dumpling-go/releases/tag/mobile-v0.1.0-beta.1) 下载签名的 `dumpling-go-android-v0.1.0-beta.1.apk`。自动方向需要 Android 14 或以上及兼容的端上识别服务。 |

### 1. 刷写 1.75C 挂件固件

1. 确认板卡背面标的是 **ESP32-S3-Touch-AMOLED-1.75C**，用支持数据传输的 USB-C 线连接电脑。Windows 在「设备管理器 → 端口」查找 `COM` 编号。macOS 或 Linux 可在连接前后对比 `ls /dev/cu.*` 或 `ls /dev/ttyACM*`。
2. 解压发布包并在解压目录打开终端。包内包括合并镜像 `dumpling-go-175c.bin`、`SHA256SUMS` 和许可文件。在 Windows 执行 `Get-FileHash .\dumpling-go-175c.bin -Algorithm SHA256`，与清单中的值比对。Linux 可用 `sha256sum -c SHA256SUMS`，macOS 可用 `shasum -a 256 -c SHA256SUMS`。
3. 安装 Python 3.11 或 3.12，然后安装刷机工具。允许先读取原板完整 Flash 备份。把以下示例中的 `COM5` 换成上一步找到的实际串口。

   ```sh
   python -m pip install esptool==4.11.0
   python -m esptool --chip esp32s3 --port COM5 --baud 460800 read_flash 0x0 ALL waveshare-175c-backup.bin
   ```
4. 关闭占用该串口的监视器。写入 **合并镜像**，地址为 `0x0`。等待工具报告写入和校验完成。

   ```sh
   python -m esptool --chip esp32s3 --port COM5 --baud 460800 write_flash 0x0 dumpling-go-175c.bin
   ```
5. 重新开机，确认手绘「餃」护符过场后进入简体中文首页。进入「设置」，用录播和音量测试检查板载麦克风和扬声器。
6. 若串口连不上，按住 BOOT 后重新上电，等系统重新枚举串口后松开，再将刷写命令里的波特率改为 `115200`。恢复原厂时，请用同型号的官方合并镜像。 [微雪 1.75C 刷写与原厂恢复](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/Firmware-Flashing) · [固件构建与诊断](firmware/README.md)

固件 `v0.1.0-dev.7` 起，「设置」可滑动调节扬声器音量和麦克风增益。默认扬声器音量为 90%，麦克风增益为 24 dB。松手保存调整，挂件重启后恢复上次设定。扬声器调至 0% 会静音。麦克风的 0 dB 是最低增益，仍可录音。

`v0.1.0-dev.9` 的首页有中英、中日和中韩三张语对卡。设置列表可上下滑动。点「扬声器音量」或「麦克风增益」进入调节页，沿粗圆环拖动，查看中间的大号数值，松手保存。「关于」中可以查看出品方和版权信息。

### 2. 安装 iPhone App

**TestFlight 分发。** 获得本项目的 TestFlight 邀请后，在 iPhone 的 App Store 安装 Apple 的 TestFlight，打开邀请并接受，再点「安装」。公开邀请需先由项目出品方完成 Apple 签名、提交和相应审核。GitHub 的 iOS Simulator ZIP 供 Mac 模拟器使用。 [Apple TestFlight](https://developer.apple.com/testflight/)

**用 Xcode 安装到自己的 iPhone。**

1. 在 Mac 安装 Xcode 26 或以上并完成首次启动。在 Xcode 的「Settings → Accounts」登录自己的 Apple 开发账户。
2. 在 [手机端发布页](https://github.com/alvin-whn/dumpling-go/releases/tag/mobile-v0.1.0-beta.1) 下载 `Source code (zip)` 并解压。打开 `ios/DumplingGo.xcodeproj`。
3. 选择 `DumplingGo` target 的「Signing & Capabilities」，启用自动签名并选择自己的 Team。项目默认 Bundle ID 为 `com.alvinedgecloud.dumplinggo`。使用个人 Team 测试时，如该标识无法注册，可以改成自己的唯一标识。
4. 用 USB 将 iPhone 连接到 Mac，解锁手机并确认信任这台电脑。按系统提示启用开发者模式并重启手机。回到 Xcode，在顶部选择真实 iPhone 为运行目的地，按 `⌘R` 构建并安装。 [Apple 真机测试说明](https://developer.apple.com/documentation/xcode/running-your-app-in-simulator-or-on-a-device)
5. 打开「饺子游」。在「翻译」页选英语、日语或韩语并点「准备语言包」。可先翻译一段输入文字。
6. 唤醒挂件，在 iPhone 的「设备」页点「搜索附近的挂件」，选择 **Dumpling Go** 并允许蓝牙。核对两端六位数字并分别确认。首次语音会话时允许语音识别。系统需要支持当前语言对的端上识别与翻译。

**在 Mac 模拟器预览。** 下载并解压上表的模拟器包。在 Xcode 中打开「Xcode → Open Developer Tool → Simulator」，启动一个 iPhone 模拟器。在解压目录的终端执行：

```sh
xcrun simctl list devices booted
xcrun simctl install booted DumplingGo.app
xcrun simctl launch booted com.alvinedgecloud.dumplinggo
```

模拟器可查看界面。蓝牙配对和挂件录播需要真机。 [浅色翻译页](docs/media/ios-conversation-light.png) · [深色设备页](docs/media/ios-device-dark.png)

### 3. 安装 Android App

1. 在 Android 手机上从 [手机端发布页](https://github.com/alvin-whn/dumpling-go/releases/tag/mobile-v0.1.0-beta.1) 下载 `dumpling-go-android-v0.1.0-beta.1.apk`。发布页同时提供 SHA-256 清单和签名指纹。
2. 在系统的下载通知或「文件」应用中打开 APK。如果系统要求，进入当前下载来源的「允许安装此来源的应用」设置，开启后返回安装。安装完成后，可关闭该来源的安装权限。
3. 打开「饺子游」，在「翻译」页选择语言并通过 Wi-Fi 点「准备离线语言包」。先用文字确认下载完成。
4. 在「设备」页允许「附近设备」，搜索并连接 **Dumpling Go**，核对两端六位数字。使用挂件录音时，点「启用设备语音处理」，授予系统语音服务所需的权限。
5. 默认端上翻译结果显示在 Android 手机上。设备页配置自己管理的兼容 HTTPS 翻译服务时，可将译文和可选播报回送到挂件。开始前请确认服务支持所选语言对。

   开发者也可以打开 USB 调试并运行 `adb install -r dumpling-go-android-v0.1.0-beta.1.apk`。如果之前安装了不同签名的自建版本，Android 会拒绝覆盖；确认无需保留旧版数据后才卸载旧版。 [Android ADB 安装文档](https://developer.android.com/tools/adb#move)

## 挂件对话

1. 在挂件首页选择英语、日语或韩语。dev.14 点击「实时翻译」，早期固件点「开始对话」。需要指定起始方向时，dev.14 可先点「互换」。
2. 手机与固件支持自动方向时，双方可轮流点「开始说话」。录音检测到句末停顿后送译，也可点「结束录音」。手机根据整句录音判断当前语对中的源语言。
3. 读到的原文与译文会回传圆屏，译文语音准备好后由挂件扬声器播报。使用 Android 默认端上服务时，译文保留在手机端。
4. 识别不明确时请重说。设备或服务暂不支持自动方向时，可在相应界面使用「说中文」和目标语言按钮。具体支持以手机系统语音服务和真机验证为准。

[自动对话预览](docs/media/host-ui-preview-chat-automatic.png) · [圆屏预览](docs/media/host-ui-preview-contact.png) · [BLE 应用协议](docs/ble-protocol.md) · [评奖与拍摄素材](docs/demo-video.md) · [隐私说明](docs/privacy.md)

## 系统架构

| 端 | 职责与首版选型 |
| --- | --- |
| ESP32 挂件 | 466 × 466 圆屏、触控、板载音频和电源管理。ESP-IDF、1.75C 板级支持包、LVGL 9 和 NimBLE。固件拆分为板级驱动、界面、会话状态机、采录与回放、BLE 和电源管理。 |
| iPhone | SwiftUI、Core Bluetooth、Apple Speech、Translation 和 AVFAudio。以 iOS 18 为最低目标，逐机检查语言包与端上识别能力。 |
| Android | Native Android 界面、Bluetooth GATT、端上 SpeechRecognizer、ML Kit 手机端文字翻译与 Android TTS。挂件结果可通过用户配置的兼容 HTTPS 翻译服务回传。 |

挂件录音经 BLE 上行，手机解码后识别并翻译，先回传双语文本，再把合成音频回传给挂件扬声器。会话按句半双工运行，播报时暂停采音。闲置时优先灭屏保连接，长时休眠和侧键唤醒留待板上测量。

[Waveshare 1.75C 规格](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C) · [板卡固件示例](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/ESP-IDF) · [Apple Translation](https://developer.apple.com/documentation/translation)

### BLE v1

手机作中心设备，挂件作外设，使用自定义 GATT。控制采用带确认的写入和 Indicate，音频上行用 Notify，下行用 Write Without Response。连接后协商版本、编解码格式和实际分片大小。音频帧带回合编号与序号，双方按接收缓冲额度发送，句末以总帧数核对收齐情况。断连取消当句，重连回到待说，音频和文本特征启用配对加密。

用 16 kHz、16 位、单声道 PCM 跑通收音与播放。挂件使用独立帧 IMA ADPCM，音频净载约 8 kB/s，包含基础应用帧头约 9 kB/s，实际开销随分片而变。

[Espressif GATT 数据交换](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/ble/get-started/ble-data-exchange.html) · [Apple Core Bluetooth](https://developer.apple.com/documentation/corebluetooth)

## MVP 里程碑

1. 在实物上验证显示、触摸、采音、播报、电量，以及 BLE 音频双向传输。
2. 做通一个中英回合，再扩展到中日和中韩。完成双语字幕、重播、CJK 字库和断连恢复。
3. 验收六个方向，覆盖安静和街边环境。热机目标为停说到挂件显示译文 P95 ≤ 4 秒，到扬声器首声 P95 ≤ 5 秒。记录佩戴收音、链路吞吐和各运行状态的电流。

会话以手机 App 保持前台为基线。自动方向准确率、整句延迟和锁屏行为均需真机验证。

## 出品与许可

**ALVIN EDGE CLOUD 出品**

Copyright © 2026 ALVIN EDGE CLOUD. All Rights Reserved.

项目代码和技术文档采用 [Apache License 2.0](LICENSE)。品牌图稿及出品标识的权利由出品方保留。
