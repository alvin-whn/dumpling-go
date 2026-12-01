# 饺子游固件 · Dumpling Go

本阶段提供挂件端原型，可独立检查圆屏、触控、双麦克风、扬声器、电量和 BLE。iPhone App 尚未交付，真实翻译流程和硬件验收仍待完成。

`0.1.0-dev.2` 增加故障恢复与回归验证。蓝牙握手确认后才显示已连接，控制发送超时会释放连接。停止与返回用独立触控队列。启动过场可点按跳过，长字幕按完整 UTF-8 字符截断并提示到手机查看。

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

从 [预发行页面](https://github.com/alvin-whn/dumpling-go/releases) 下载并解压刷机包。按提交复测时，从成功的 [Firmware 构建](https://github.com/alvin-whn/dumpling-go/actions/workflows/firmware.yml) 下载对应产物。产物包含 `dumpling-go-175c.bin`、`SHA256SUMS`、`dependencies.lock`、本指南及许可文件。`third-party/` 收录实际参与构建的第三方组件许可和 NOTICE 文件。在解压目录用 `sha256sum -c SHA256SUMS` 校验，或在 PowerShell 用 `Get-FileHash .\dumpling-go-175c.bin -Algorithm SHA256` 将结果与清单比对。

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
| 开机并切换英、日、韩语模式 | 出品页和护符过场之后进入圆屏首页。点选的位置与实际触发的模式一致。 |
| 打开「设置」并点「播放测试音」 | 内置扬声器播出短提示音。 |
| 点「麦克风录播」，对着挂件说一句话 | 约 4 秒后扬声器回放录音。可点「结束录音」提前回放。 |
| 检查有电池或 USB 供电时的状态 | 读到有效电量时显示电量。无电池时电量可以未知。 |
| 用通用 BLE 调试器扫描并连接 | 扫描响应中的设备名为 `Dumpling Go`。进入自定义服务后可读 Device Info，并按 BLE 文档验证配对与订阅。 |

### 重复与故障验收

| 场景 | 建议验收方式 |
| --- | --- |
| 启动与触控 | 分别使用 USB 和电池冷启动。各重复 10 次，观察首屏、点按跳过及语言选项。过场上的一次点击应仅跳过过场。 |
| 录放切换 | 连续录放 20 次，穿插提前结束录音、播报中返回和立即播放测试音。检查有无爆音、上一轮尾音或无声。 |
| BLE 恢复 | 连续连接与断开 20 次。在录音和播报中断开，或用通用 BLE 调试器退订后重新订阅，验证旧句终止、重新握手及新句正常。 |
| 电源和长时运行 | 对比 USB、带电池供电和充电时的电量显示。连续运行 30 分钟，记录重启、界面卡死和录放音异常。 |

记录板卡 SKU、固件版本、串口日志及每项结果。CI 执行主机上的编解码及会话故障回归，板上结果在真机执行后填写。 [BLE 调试说明](https://github.com/alvin-whn/dumpling-go/tree/main/firmware/components/jz_ble)
