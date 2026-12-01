# 饺子游隐私说明

适用于 ALVIN EDGE CLOUD 出品的饺子游 iPhone 与 Android App。

## 录音、文字和蓝牙

- 点按挂件的录音按钮后，当前句子的音频从挂件经已认证的 BLE 连接传到手机。手机使用系统端上语音识别。会话结束、取消或断开时，相应录音与分片会释放。项目不提供账号登录或对话历史云同步。
- iPhone 使用 Apple 的系统语言包处理识别与翻译。需要时由系统下载语言包，译文和可选播报可经 BLE 返回已配对的挂件。
- Android 默认在手机上用 Google ML Kit 翻译并显示结果。Google 说明其文字输入和输出在手机上处理，SDK 可向 Google 发送使用和性能指标，并联网更新模型和组件。 [Google ML Kit 隐私说明](https://developers.google.com/ml-kit/terms)
- 如果用户主动启用了自建 HTTPS 翻译服务，Android 会向该服务发送当前句子的识别文字及源、目标语言。该服务的保留与处理规则由其运营方管理。可在设备页停用回传。

## 权限与清除

蓝牙权限用于搜索和连接挂件。语音识别权限用于处理当前录音。用户可随时在系统设置中撤回权限。在 Android App 中停用回传可清除已配置的自建端点。也可以通过系统卸载 App 清除其本机数据。语言包由各平台的系统或 SDK 管理。

项目隐私问题可通过 [GitHub Issues](https://github.com/alvin-whn/dumpling-go/issues) 联系维护者。请在报告故障时省略会话内容和配对号码。
