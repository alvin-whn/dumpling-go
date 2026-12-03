# 饺子游 · Dumpling Go for iPhone

这是饺子游挂件的 SwiftUI 伴侣 App，最低支持 iOS 18。在「翻译」页可直接输入文字，双向翻译普通话与英语、日语或韩语。「设备」页可搜索附近的饺子游挂件并通过 iPhone 系统界面配对。

## 运行

在装有 iOS 模拟器的 Mac 上用 Xcode 16 或更高版本打开 `DumplingGo.xcodeproj`，选择 `DumplingGo` scheme 和一个 iPhone 运行。模拟器构建可使用以下命令。

```sh
xcodebuild -project ios/DumplingGo.xcodeproj -scheme DumplingGo \
  -configuration Debug -destination 'generic/platform=iOS Simulator' \
  -derivedDataPath ios/DerivedData CODE_SIGNING_ALLOWED=NO build
xcrun simctl install booted ios/DerivedData/Build/Products/Debug-iphonesimulator/DumplingGo.app
xcrun simctl launch booted com.alvinedgecloud.dumplinggo
```

Debug 模式下可添加 `--device-preview` 直接打开设备页，添加 `--language japanese` 或 `--language korean` 预选语言。系统明暗外观可使用 `xcrun simctl ui booted appearance light` 或 `dark` 切换。

安装到 iPhone 时，在 Xcode 的 Signing & Capabilities 选择有设备运行权限的开发团队。签名团队由实际分发方配置。Bundle ID 为 `com.alvinedgecloud.dumplinggo`。

## Windows 准备真机测试包

在有权运行工作流的仓库中，打开 **Actions → iOS → Run workflow**，勾选 `package_unsigned_device`。GitHub 的 macOS 运行器会构建 iPhone 真机 IPA。成功后下载 `dumpling-go-ios-device-unsigned-*` 工件，解压并核对包内 `SHA256SUMS`。 [iOS 工作流](https://github.com/alvin-whn/dumpling-go/actions/workflows/ios.yml)

该 IPA 需要签名才能装到 iPhone。已有付费开发者账号时，可以从 Windows 用支持该账号的 IPA 签名工具做 USB 安装，或由开发者团队在 macOS CI 中签名并分发。免费个人团队的描述文件有效期为 7 天。饺子游目前等待公开签名安装包。 [Apple 账号及签名说明](https://developer.apple.com/cn/help/account/basics/about-your-developer-account/) · [GitHub CI 签名说明](https://docs.github.com/en/actions/how-tos/deploy/deploy-to-third-party-platforms/sign-xcode-applications)

## 真机操作

1. 在「翻译」页选择语言组合，点「准备语言包」并完成 iPhone 的系统下载。可在文字输入框验证两个翻译方向。
2. 打开挂件电源，在「设备」页点「搜索附近的挂件」并选择设备。iPhone 出现配对提示时，核对手机和挂件上的号码，号码相同才确认。
3. App 保持在前台，在挂件选择语言和发言方向。授权 iPhone 的语音识别后，挂件录音由 iPhone 端上识别与翻译。支持自动模式的挂件可以让 iPhone 在当前语言对内判断发言方向，两种语言均需可端上识别。无法可靠判断时，App 结束当句并提示重说或改用手动方向。
4. App 先将原文和译文发回挂件，再生成可选播报音频。「设备」页的「挂件播报译文」可控制播报，关闭时继续返回字幕。

文本翻译可独立于挂件使用。示例对话和「数字比对说明」里的号码仅用于演示。系统语言包下载、近距离蓝牙配对、挂件录音与播报以真机验证为准。

蓝牙连接限时使用系统单调时钟。App 的隐私清单申报该计时用途，配对号码由 iPhone 系统和挂件处理。[Apple 所需用途 API](https://developer.apple.com/documentation/bundleresources/app-privacy-configuration/nsprivacyaccessedapitypes/nsprivacyaccessedapitype)

## Windows 静态检查

从仓库根目录运行以下命令，检查工程源码归属、scheme、权限说明、图标格式和 Swift 语法树。

```text
python -m pip install openstep-parser==2.0.3 tree-sitter==0.27.0 tree-sitter-swift==0.7.4
python ios/tools/check_project.py
```

Apple 运行时、设备权限和 SwiftUI 类型检查由 Xcode 构建与设备测试验证。Apple Translation 的系统语言包通过 App 中的原生操作准备。[Apple Translation](https://developer.apple.com/documentation/translation) · [Xcode App 图标资产](https://developer.apple.com/documentation/xcode/configuring-your-app-icon)

可使用 Swift 编译器运行自动方向的离线决策测试。测试输入为固定的转写结果和置信度，实际识别质量由 iPhone 真机验证。[Apple Speech 置信度](https://developer.apple.com/documentation/speech/sftranscriptionsegment/confidence) · [Apple Natural Language 语种判断](https://developer.apple.com/documentation/naturallanguage/nllanguagerecognizer)

```sh
swiftc -swift-version 5 ios/DumplingGo/BLE/BLEWire.swift ios/DumplingGo/BLE/IMAADPCM.swift \
  ios/DumplingGo/Services/SpeechDirection.swift ios/Tests/SpeechDirectionChecks.swift \
  -o /tmp/dumpling-go-speech-direction
/tmp/dumpling-go-speech-direction
```
