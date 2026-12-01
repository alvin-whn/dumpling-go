<div align="center">
  <img src="assets/brand/jiaoziyou-mark.png" alt="饺子游主标。手绘繁体餃字、饺子褶边、金色挂绳和青玉圆章" width="208">
  <h1>饺子游 · Dumpling Go</h1>
  <p>用圆屏挂件说话、看译文和听播报的随身翻译器。</p>
</div>

项目处于设计与原型阶段。首版面向普通话与英语、日语、韩语的六个翻译方向，使用 Waveshare ESP32-S3-Touch-AMOLED-1.75C 和 iPhone。

[固件构建、刷机与板载自检](firmware/README.md) · [BLE 应用协议](docs/ble-protocol.md) · [评奖与拍摄素材](docs/demo-video.md)

板卡固件原型提供出品过场、语言选择、BLE 广播、麦克风录音回放和扬声器测试。真实翻译由后续 iPhone App 接入。

## 使用流程

1. 在 iPhone 上配对挂件并准备所需语言包。
2. 挂件开机显示 ALVIN EDGE CLOUD 出品页和「餃」字护符过场。用户在首页选择英、日或韩语，然后点「开始对话」。
3. 会话页用「说中文」和「说目标语言」两个大触区确定当句方向。用户轮流说话，检测到句末停顿后送译，必要时可手动结束。
4. 圆屏显示原文和译文，优先放大译文，再由挂件播报。用户可以重播或继续下一句，iPhone 会话页显示全文。

## 系统架构

| 端 | 职责与首版选型 |
| --- | --- |
| ESP32 挂件 | 466 × 466 圆屏、触控、板载音频和电源管理。ESP-IDF、1.75C 板级支持包、LVGL 9 和 NimBLE。固件拆分为板级驱动、界面、会话状态机、采录与回放、BLE 和电源管理。 |
| iPhone | 配对、设备管理、语音识别、语言判断、文本翻译和语音合成。以 iOS 18 为最低目标，采用 SwiftUI、Core Bluetooth、Speech、Translation 和 AVFAudio。逐机检查语言包与本地语音识别能力。 |

挂件录音经 BLE 上行，iPhone 解码后识别并翻译，先回传双语文本，再把合成音频回传给挂件扬声器。会话按句半双工运行，播报时暂停采音。闲置时优先灭屏保连接，长时休眠和侧键唤醒留待板上测量。

[Waveshare 1.75C 规格](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C) · [板卡固件示例](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/ESP-IDF) · [Apple Translation](https://developer.apple.com/documentation/translation)

### BLE v1

iPhone 作中心设备，挂件作外设，使用自定义 GATT。控制采用带确认的写入和 Indicate，音频上行用 Notify，下行用 Write Without Response。连接后协商版本、编解码格式和实际分片大小。音频帧带回合编号与序号，双方按接收缓冲额度发送，句末以总帧数核对收齐情况。断连取消当句，重连回到待说，音频和文本特征启用配对加密。

用 16 kHz、16 位、单声道 PCM 跑通收音与播放。首版拟用独立帧 IMA ADPCM，音频净载约 8 kB/s，包含基础应用帧头约 9 kB/s，实际开销随分片而变。

[Espressif GATT 数据交换](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/ble/get-started/ble-data-exchange.html) · [Apple Core Bluetooth](https://developer.apple.com/documentation/corebluetooth)

## MVP 里程碑

1. 在实物上验证显示、触摸、采音、播报、电量，以及 BLE 音频双向传输。
2. 做通一个中英回合，再扩展到中日和中韩。完成双语字幕、重播、CJK 字库和断连恢复。
3. 验收六个方向，覆盖安静和街边环境。热机目标为停说到挂件显示译文 P95 ≤ 4 秒，到扬声器首声 P95 ≤ 5 秒。记录佩戴收音、链路吞吐和各运行状态的电流。

首版以 iPhone App 前台会话为基线。自动切换方向和锁屏后从挂件发起新回合分别进行真机验证。

## 出品与许可

**ALVIN EDGE CLOUD 出品**

Copyright © 2026 ALVIN EDGE CLOUD. All Rights Reserved.

项目代码和技术文档采用 [Apache License 2.0](LICENSE)。品牌图稿及出品标识的权利由出品方保留。
