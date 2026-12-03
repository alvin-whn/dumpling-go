# 饺子游固件 · Dumpling Go

挂件固件可独立检查圆屏、触控、录音、扬声器、电量和 BLE。与兼容的手机 App 配对后使用语音翻译，手机与挂件的完整流程需在实物上验收。

`0.1.0-dev.15` 更新了圆屏开机过场，并在「关于」补上芯片和板卡致谢。首页选择外语、互换语言顺序，点「实时翻译」开启会话；兼容的手机 App 仍可自动判断发言方向。设置包括本地录播、音量测试、屏幕亮度、熄屏延时和手机校时。详见 [圆屏与素材说明](components/jz_ui/README.md)及 [各版验证记录](../CHANGELOG.md)。

仅用于 **Waveshare ESP32-S3-Touch-AMOLED-1.75C**（SKU 33691 或 33692）。这两种 SKU 分别为含电池和无电池版本。请核对设备型号后再刷写。 [微雪 1.75C 规格](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C)

## 从源码构建

安装并激活 **ESP-IDF v5.5.5**，执行 `idf.py --version` 确认版本。以下命令从仓库根目录运行。

```sh
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py merge-bin --format raw --flash-offset 0x0 --output dumpling-go-175c.bin
```

工程使用 32 MB Flash 和 6 MiB 应用分区。合并文件位于 `firmware/build/dumpling-go-175c.bin`，含引导程序和分区表，刷写起始地址为 `0x0`。ESP-IDF 的 `idf.py -p COM5 flash monitor` 可直接刷写构建产物并打开日志。 [ESP-IDF v5.5.5 命令参考](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-guides/tools/idf-py.html)

## 刷写合并固件

从 [dev.15 预发行](https://github.com/alvin-whn/dumpling-go/releases/tag/v0.1.0-dev.15) 下载并解压 1.75C 刷机包。按提交复测时，从成功的 [Firmware 构建](https://github.com/alvin-whn/dumpling-go/actions/workflows/firmware.yml) 下载对应产物。产物包含 `dumpling-go-175c.bin`、`SHA256SUMS`、`dependencies.lock`、本指南及许可文件。`third-party/` 收录实际参与构建的第三方组件许可和 NOTICE 文件。在解压目录用 `sha256sum -c SHA256SUMS` 校验，或在 PowerShell 用 `Get-FileHash .\dumpling-go-175c.bin -Algorithm SHA256` 将结果与清单比对。

1. 用支持数据传输的 USB-C 线连接设备，确认串口并关闭占用它的串口监视器。命令以 Windows 的 `COM5` 为例，请替换为实际端口。
2. 在 Python 3.11 或 3.12 环境安装刷机工具。

   ```sh
   python -m pip install esptool==4.11.0
   ```

3. 首次刷写前可保存原板的完整 Flash，方便恢复设备数据。请把备份留在本地。

   ```sh
   python -m esptool --chip esp32s3 --port COM5 --baud 460800 read_flash 0x0 ALL waveshare-175c-backup.bin
   ```

4. 将饺子游合并固件写入 `0x0`。刷写会覆盖合并镜像范围内的原有内容。

   ```sh
   python -m esptool --chip esp32s3 --port COM5 --baud 460800 write_flash 0x0 dumpling-go-175c.bin
   ```

刷写后重新开机。若工具无法连上芯片，关闭串口监视器，按住 BOOT 后重新上电进入下载模式，再试 `115200` 波特率。需要恢复出厂演示时，可下载微雪 **1.75C** 对应的合并原厂镜像，按微雪说明刷写到 `0x0`。 [1.75C 原厂恢复说明](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/Firmware-Flashing) · [esptool v4 命令参考](https://docs.espressif.com/projects/esptool/en/release-v4/esp32s3/esptool/basic-commands.html)

## 到货自检

| 设备操作 | 检查结果 |
| --- | --- |
| 开机并切换英、日、韩语模式 | 金色与青玉色弧光点亮「餃」徽章，随后徽章缩入首页顶部。选外语后可点「互换」，确认上下两行对调。 |
| 打开「设置 → 音量测试」并点「播放测试音」 | 内置扬声器播出短提示音。 |
| 在「设置 → 录播测试」点「开始录音」，对着挂件说一句话 | 约 4 秒后，先听短提示音，再听录到的人声。可点「结束录音」提前回放。 |
| 进入「音量」「麦克风」或「亮度」 | 沿粗圆环拖动，中央数字随手指变化。松手保存，重启后保留。 |
| 检查充电、熄屏和校时 | 电池未读到电量时显示横线。通过「亮度」选择熄屏延时，熄屏后点按唤醒。配对兼容手机 App 后，在「时间」点「从手机校时」。 |
| 用通用 BLE 调试器扫描并连接 | 扫描响应中的设备名为 `Dumpling Go`。进入自定义服务可读 Device Info。订阅 Control 和 Audio Up 后，核对手机系统弹窗和挂件的六位数字，一致时在两边确认。认证完成后按 BLE 文档发送 HELLO。 |

请在挂件空闲时发起配对。录音和播报时，挂件会拒绝新的配对请求，当前音频可继续完成。

### 真机验收记录

2026 年 12 月 3 日，Waveshare 1.75C 样机经 COM6 更新至 v0.1.0-dev.15。应用分区写入了 2,270,928 字节，SHA-256 为 2e4ee845aaf791abb1615a0dee911b7b89bc70cc64ec99e7e3c21639b35d22f2。写入校验、固件版本、启动与 BLE 状态已核对。圆屏动画和致谢页面以 LVGL 主机实渲染验收。

2026 年 12 月 3 日，Waveshare 1.75C 样机经 COM6 更新应用分区至 `v0.1.0-dev.14`（`96ec4d9`）。写入校验通过，串口记录了固件版本、触控初始化、蓝牙广播和 `event=ready`，启动时音频故障计数为 0。本次验证覆盖刷写和启动。实拍画面、长时间运行、手机配对、翻译与校时列入后续真机联调。

2026 年 12 月 3 日，Waveshare 1.75C 样机运行 `v0.1.0-dev.9`（`a1d38dc`），已确认刷写校验、正常开机和 BLE 广播启动。扬声器音量 99%、麦克风增益 24 dB 时，电脑外放 3 秒参考音。电脑停声后，操作者确认挂件在提示音之后复播了一串声音。该次录音共 200 帧，其中 75 帧由 800 Hz 主导；1500 Hz 未达到检测门槛。这次验证覆盖外部参考音的本地采集和回放。 [固件构建和回归结果](https://github.com/alvin-whn/dumpling-go/actions/runs/47040736516)

后续复测时，可将扬声器音量设为约 90%，麦克风增益设为 24 dB，距离挂件约 10–15 厘米依次录制中文和英文各一句。提示音之后应能听清整句。如果声音失真，降到 18 dB 后用相同距离和音量重测。麦克风支持 0–30 dB，步进 3 dB。手机联调覆盖中译英、英译中、圆屏原文与译文及扬声器播报。

### 重复与故障验收

| 场景 | 建议验收方式 |
| --- | --- |
| 启动与触控 | 分别使用 USB 和电池冷启动。各重复 20 次，观察首屏、点按跳过及语言选项。过场上的一次点击应仅跳过过场。 |
| 录放切换 | 连续录放 50 次，穿插提前结束录音、播报中返回和立即播放测试音。检查有无爆音、上一轮尾音或无声。 |
| BLE 配对与恢复 | 测两边数字一致确认、挂件拒绝、手机拒绝、等待超时和重连。录音和播报中断开，或用通用 BLE 调试器退订后重新订阅，验证旧句终止、重新握手和新句正常。连接准备超时后应恢复可发现。 |
| 电源和长时运行 | 对比 USB、带电池供电和充电时的电量显示。先做 30 分钟快速验收，再做 8 小时运行，交替观察待机与录放、重连。记录重启、挂起、音频异常和运行指标。 |

### 主机压力回归

发布流水线使用生产 C 源码和可控的主机硬件替身。应用层每次跑 900 次启动流程、12,000 轮重连和混合会话，推进约 67 天模拟时间。板级每次跑 500 个独立启动进程与 30,000 轮录放。BLE 传输每次覆盖 22 种故障与恢复场景，共 2,880 条模拟物理连接。圆屏测试执行 12,096 次换页和 128 次显示销毁与重建，跨越 32 位计时回绕。

主机时钟按测试需要推进。实物连续工作时长、功耗及射频重连以板上测试记录为准。

### 故障记录

通过 USB 打开 115200 波特率串口监视器。设备启动完成和进入「设置」时会输出一行 `jz_health`，包含固件版本、复位原因、运行时长、堆和任务栈余量、BLE 认证及握手状态、音频错误和队列拥堵计数。记录板卡 SKU、你的操作、预期和实际结果，再附对应的健康摘要及异常日志。摘要只取运行指标。

CI 执行编解码、会话故障、板级模拟和宿主圆屏回归。板上结果在实物执行后填写。 [BLE 调试说明](https://github.com/alvin-whn/dumpling-go/tree/main/firmware/components/jz_ble)
