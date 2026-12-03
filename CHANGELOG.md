# 饺子游固件迭代记录

适用于 Waveshare ESP32-S3-Touch-AMOLED-1.75C。通过主机回归、刷入样机和用户真机试用是三种不同的验证结果。下表按版本记录当时的问题、处理及已知结果。

| 版本 | 原因 | 修改与结果 |
| --- | --- | --- |
| **v0.1.0-dev.15** | 改善开机动效，增加硬件致谢。 | 在 466 × 466 AMOLED 上以墨黑为底，金色与青玉弧光先后点亮「餃」护符，中英片名淡入，约 2.1 秒后徽章缩入首页。「关于」加入 Espressif ESP32-S3 和微雪 Waveshare。主机交互与长时回归 2/2 通过。2026 年 12 月 3 日使用 ESP-IDF 5.5.5 构建，样机 COM6 应用分区刷写校验通过，串口确认 dev.15 正常启动、BLE 可用、启动音频故障为 0。 [固件预发行](https://github.com/alvin-whn/dumpling-go/releases/tag/v0.1.0-dev.15) · [构建记录](https://github.com/alvin-whn/dumpling-go/actions/runs/47082171791) |
| **v0.1.0-dev.14** | 用户确认开机、首页、设置和关于页的最终设计，需要在挂件上运行这一版。 | 实现「餃」徽章过场、三语语对和互换、七项设置、圆环调节、亮度和熄屏延时、BLE 手机校时、完整出品标识、仓库地址与彩蛋。Windows 圆屏交互和长时回归通过。2026 年 12 月 3 日用 ESP-IDF 5.5.5 构建，经 COM6 从 `0x10000` 刷写应用分区并通过哈希校验，重启后串口确认 `event=ready`、`version=0.1.0-dev.14`、`ble=1`、`audio_faults=0`。整机配对、手机校时、实景翻译和界面照片待现场验收。 [96ec4d9](https://github.com/alvin-whn/dumpling-go/commit/96ec4d9) |
| **v0.1.0-dev.13** | 测试音已足够响，人声仍偏轻，单纯增加回放增益的提升有限。 | 对本地人声回放进行频响整形和动态限幅，改善实际扬声器上的清晰度。用户在扬声器 100%、麦克风 24 dB、同一距离复测，确认“够响，整句清楚”。 [f182f56](https://github.com/alvin-whn/dumpling-go/commit/f182f56) |
| **v0.1.0-dev.12** | dev.11 能听清整句，安静环境下仍觉偏轻。 | 为很轻的录音增加回放增益上限和调节余量。用户在扬声器 100%、麦克风 24 dB 时确认人声比上版更响，整句仍偏轻。对比测试音后确认扬声器能达到所需音量，问题集中在人声回放。 [50bf2d4](https://github.com/alvin-whn/dumpling-go/commit/50bf2d4) |
| **v0.1.0-dev.11** | 用户把音量拖至 100% 后，松手自动退回 90%，圆环也不易触达。 | 将圆环加粗、靠近屏边并扩大有效调节范围，松手保存最后预览值。用户确认 100% 能保持，18 dB 和 24 dB 的复测都能听清整句，人声仍偏轻。 [97aa036](https://github.com/alvin-whn/dumpling-go/commit/97aa036) |
| **v0.1.0-dev.10** | 在关窗的安静环境下，用户确认人声已完整录入，回放仍很微弱。 | 加入本地回放人声归一化和峰值保护。用户确认声音更响，仍偏小或不易听清。dev.10 是样机测试版本，此处链接对应的音频改动提交。 [2d42339](https://github.com/alvin-whn/dumpling-go/commit/2d42339) |
| **v0.1.0-dev.9** | 录播提示音存在，人声回放偏弱，需要分别验证扬声器、采集和复播。 | 优化环形触控并增加采集诊断。样机刷写校验、开机和 BLE 广播启动通过。电脑停止播放交替参考音后，用户确认挂件复播了一串声音。随后人声复测确认能完整录下，播放音量很低。 [a1d38dc](https://github.com/alvin-whn/dumpling-go/commit/a1d38dc) · [真机记录](https://github.com/alvin-whn/dumpling-go/commit/0c83a95) |
| **v0.1.0-dev.8** | 双滑条在 1.75 英寸屏上偏细，首页标识挤占操作空间。 | 改为首页直接选语对、设置可滑动、音量和麦克风各有粗圆环，并加入护符开机过场及关于页。补上设置手势唤醒。用户回报录播仍只有提示音清楚，继续检查收音及回放。 [9d8f5a9](https://github.com/alvin-whn/dumpling-go/commit/9d8f5a9) · [c78f991](https://github.com/alvin-whn/dumpling-go/commit/c78f991) |
| **v0.1.0-dev.7** | 刷入 dev.6 后首次录播无声，设备缺少音量和收音调节。 | 新增扬声器音量与麦克风增益滑条和持久化，默认 90% 与 24 dB。用户确认测试音可听见，录音人声暂不可闻，排查转向采集和回放。 [139cd92](https://github.com/alvin-whn/dumpling-go/commit/139cd92) |
| **v0.1.0-dev.6** | 语对已选定时，每句话还要手动判断谁在说话，打断双向对话。 | 和兼容的手机 App 协商自动识别发言方向，保留手动入口及旧端兼容。固件构建、启动和 BLE 压测、LVGL 回归通过。样机刷机后开启录播排查，手机端到端翻译当时待验证。 [发布标签](https://github.com/alvin-whn/dumpling-go/tree/v0.1.0-dev.6) · [CI](https://github.com/alvin-whn/dumpling-go/actions/runs/46616082378) |
| **v0.1.0-dev.5** | 早期圆屏样式需要统一品牌，预览要正确覆盖中日和中韩文本。 | 重绘原创「餃」字护符和青玉主题，统一简体中文操作界面，从生产 LVGL 代码重渲染中日韩示例，修复增量构建字形依赖。CI 与 168 小时虚拟 UI 回归通过。 [发布标签](https://github.com/alvin-whn/dumpling-go/tree/v0.1.0-dev.5) · [CI](https://github.com/alvin-whn/dumpling-go/actions/runs/46613546861) |
| **v0.1.0-dev.4** | 临时启动失败、未完成的 BLE 握手与控制器忙碌需要有恢复路径。 | 圆屏初始化允许重试，电量设备注册失败可恢复，握手确认边界与断连重试得到加固。主机完成 900 次应用启动、500 次板级启动、30,000 次录放切换、12,000 次应用重连，并覆盖计时回绕。 [发布标签](https://github.com/alvin-whn/dumpling-go/tree/v0.1.0-dev.4) |
| **v0.1.0-dev.3** | 首版需要保护语音链路，且新配对不能打断手头录播。 | 加入 BLE 双端六位数字比对、认证后开放控制和音频、配对拒绝与超时恢复，以及串口健康摘要。发布流程增加板级故障模拟及配对回归。实机配对留待样机到手。 [发布标签](https://github.com/alvin-whn/dumpling-go/tree/v0.1.0-dev.3) |
| **v0.1.0-dev.2** | 默认 MTU 下长语音上传和中断恢复需要可测试、可预测。 | 握手等待 ATT 确认，传输增加独立的停滞和总时限，取消时清理旧音频，触控与音频分开排队。Windows ESP-IDF 构建、主机会话和 LVGL 回归通过。 [发布标签](https://github.com/alvin-whn/dumpling-go/tree/v0.1.0-dev.2) |
| **v0.1.0-dev.1** | 先建立 1.75C 板卡可刷入、可运行的验证基线。 | 首版含出品页、护符启动、语言选择、本地录播、测试音及 BLE 广播。ESP-IDF 5.5.5 交叉编译、ADPCM 主机测试及镜像校验完成，刷机包附组件许可。发布时板卡尚未到货。 [发布标签](https://github.com/alvin-whn/dumpling-go/tree/v0.1.0-dev.1) |

dev.14 样机刷写的应用镜像为 2,269,568 字节，SHA-256 为 `986dad750a37e2e4de5d0add5e8c39f16f922c8bcf26f0a83802ad9d09bd1e48`。此次保留引导程序、分区表和用户设置。
