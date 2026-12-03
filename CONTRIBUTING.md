# 参与饺子游开发

欢迎改进固件、手机 App、安装文档与多语言界面。先从 [系统架构](docs/architecture.md) 确认涉及的端和协议，再阅读对应的构建指南。

| 修改范围 | 本地指南 | GitHub 检查 |
| --- | --- | --- |
| 挂件固件、LVGL 界面 | [ESP-IDF 构建](firmware/README.md#从源码构建) · [主机圆屏回归](firmware/components/jz_ui/README.md) | [Firmware](https://github.com/alvin-whn/dumpling-go/actions/workflows/firmware.yml) |
| iPhone App | [Xcode 构建与静态检查](ios/README.md) | [iOS](https://github.com/alvin-whn/dumpling-go/actions/workflows/ios.yml) |
| Android App | [Gradle 构建与测试](android/README.md#构建) | [Android](https://github.com/alvin-whn/dumpling-go/actions/workflows/android.yml) |
| BLE 协议 | [线协议](docs/ble-protocol.md) · [固件 BLE 调试](firmware/components/jz_ble/README.md) | 核对固件、iOS 和 Android 的读写逻辑 |

## 提交问题

通过 GitHub Issues 说明版本、设备、复现步骤、预期行为和实际结果。固件问题请注明板卡 SKU。手机连接问题请注明手机系统、App 版本和语对。可以附经过脱敏的串口日志或截图，移除真实录音、会话文字、配对码和服务密钥。 [GitHub Issues](https://github.com/alvin-whn/dumpling-go/issues)

## 提交修改

1. 从 `main` 建立工作分支，集中修改相关组件。
2. 跑对应的构建和回归，说明实际执行的测试。圆屏或 App UI 变更可附渲染截图，并注明渲染、模拟器或真机来源。
3. 在 Pull Request 写清修改原因、影响范围和兼容性。跨端协议变更需列出旧固件配新 App 与新固件配旧 App 的预期行为。
4. 提交前确认图片、字体和其他素材可按其授权范围分发。相关许可和 NOTICE 随源码保留。

[项目主页](README.md) · [隐私说明](docs/privacy.md) · [许可证](LICENSE)
