# 饺子游 Android

Android 13 或以上。挂件搜索与配对使用系统 BLE。App 识别挂件传入的录音，按普通话与英语、日语或韩语的语对翻译。Android 14 或以上可在兼容的端上语音服务中自动判断方向。没有可用的外部录音识别能力时，App 会提示失败。

[下载与安装](../README.md#3-安装-android-app)

## 翻译与播报

- 手机端提供 Google ML Kit 离线翻译。模型首次通过 Wi-Fi 下载，译文显示在手机上。按 Google 要求，结果旁展示 Google 翻译署名。
- 在「设备 → 翻译服务与隐私」中，用户可以主动配置自己管理的、兼容 LibreTranslate 的 HTTPS 服务。应用先核验当前语对的输入与输出，再保存端点。挂件会话只向此服务器发送识别后的原文和源、目标语言。挂件录音保留在手机端的语音处理流程中。
- 自建服务返回的译文可以发回挂件。手机上已安装目标语言的离线播报语音时，App 可以继续回传扬声器用的音频。语音无法生成时，挂件仍显示译文。
- Google ML Kit 说明其输入和输出在手机处理，SDK 可能为了维护和改进上传性能与使用指标。Android 系统语音的端上支持依赖所选语音服务和已下载模型。

[Google ML Kit 翻译使用条件](https://developers.google.com/ml-kit/language/translation/translation-terms) · [Google ML Kit 隐私说明](https://developers.google.com/ml-kit/terms) · [LibreTranslate API](https://docs.libretranslate.com/api/operations/translate/)

## 构建

使用 JDK 17、Android SDK 36、SDK Build Tools 35.0.0，从本目录执行：

```sh
./gradlew testReleaseUnitTest lintRelease assembleRelease
```

Windows PowerShell 使用 `.\gradlew.bat`。CI 生成的未签名 APK 位于 `app/build/outputs/apk/release/app-release-unsigned.apk`，公开发布页提供经签名与 SHA-256 校验的 APK。
