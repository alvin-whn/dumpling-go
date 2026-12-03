# 微雪评奖与视频素材

视频展示饺子游作为随身翻译挂件的实际使用。出品署名使用 ALVIN EDGE CLOUD，片头沿用固件里的出品卡和繁体「餃」字护符。

## 素材索引

| 素材 | 来源 |
| --- | --- |
| 繁体「餃」字主标全尺寸 PNG | [品牌原图](../assets/brand/jiaoziyou-mark.png) |
| GitHub 横幅和启动 GIF | [品牌横幅](../assets/brand/dumpling-go-readme-banner.svg) · [启动动画](../assets/brand/jiaoziyou-boot.gif) |
| 启动出品图标、RGB565 画面和字体许可 | [圆屏启动资源](../firmware/components/jz_ui/assets/) |
| 启动过场、语言首页、会话和诊断 | [LVGL 实现](../firmware/components/jz_ui/jz_ui.c) |
| 刷机、自检与真机记录 | [固件指南](../firmware/README.md) |
| dev.15 圆屏原尺寸渲染 | [首页](media/pendant-v015/home.png) · [设置](media/pendant-v015/settings-overview.png) · [三阶段译文合图](media/pendant-v015/translation-stages.png) |
| 样机与配件实拍 | [原包装](media/pendant-v015/waveshare-package.jpg) · [开箱](media/pendant-v015/waveshare-unboxing.jpg) |
| 六位数字比对页 | [示例配对界面](media/host-ui-preview-pairing.png) |
| 微雪投稿封面和圆屏交互图，1920 × 1080 | [概念渲染封面](media/waveshare-dumpling-go-cover.jpg) · [圆屏交互图](media/waveshare-dumpling-go-round-ui.jpg) |
| iPhone 17 模拟器原图 | [浅色翻译页](media/ios-conversation-light.png) · [深色设备页](media/ios-device-dark.png) |

下图由固件的 LVGL 界面在电脑上渲染。会话字幕使用模拟数据，用于设计预览和视频分镜。

![启动、语言首页、模拟会话和自检界面](media/host-ui-preview-contact.png)

## 真机联调与补拍镜头

| 镜头 | 操作与验收标准 |
| --- | --- |
| 外观与开机 | 录一个从挂绳、板子正面到按键开机的连续镜头，包含出品署名、护符过场和语言首页。 |
| 圆屏操作 | 从正面录触控选择英、日、韩，进入会话再返回。保留一次页面全程，便于剪辑看清触区和圆屏文字。 |
| 本地录放音 | 在诊断内用挂件录一句，再拍同机回放；另录测试音。镜头内保留操作和声音。 |
| BLE 可发现与握手 | 让挂件和手机同框，展示扫描到 Dumpling Go、双端数字比对和会话握手后的状态变化。剪辑时用示例画面演示六位数字。 |
| 完整翻译回合 | iPhone 端接通后补拍。先用一个镜头收下说话、挂件显示原文与译文、挂件播报以及对方回说。 |
| 户外实用场景 | 户外和挂件佩戴测试通过后再补拍，记录环境噪声、麦克风口距和手机位置。 |

保留未剪辑的原视频、对应固件版本或提交号、测试句与异常记录。建议另存一份干净的播报音轨，用于剪辑时和真实现场音对照。画面角落可以标注「界面预览」「板载自检」或「真机翻译」，当镜头属于对应测试时使用。

Copyright © 2026 ALVIN EDGE CLOUD. All Rights Reserved.
