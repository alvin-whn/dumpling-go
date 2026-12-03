# 饺子游圆屏界面

组件面向 466 × 466 的 AMOLED，包含启动过场、语对选择、双向会话和设置。`jz_ui_init()` 和 `jz_ui_set_state()` 由固件主任务持有 BSP 显示锁时调用。触控回调提交事件，由主任务更新设备状态。点按可跳过启动过场。页面切换和启动结束时会等当前触点抬起，再接受下一次点按。护符启动时轻摆，固件由 LVGL 绘制，同步提供 [GIF 素材](../../../assets/brand/jiaoziyou-boot.gif)。

首页直接选择中英、中日或中韩。进入「设置」后上下滑动，点进扬声器音量或麦克风增益，沿粗圆环拖动，松手保存。「关于」显示出品方、版权说明和开源协议。「麦克风录播」和「播放测试音」可离线运行，试录时可点「结束录音」。设备未能读取电量时显示「电量未知」。

手机发起蓝牙数字比对时，挂件显示六位配对号码，包括开头的零。只有两个屏幕上的号码相同时才点「确认」，号码不同则点「拒绝」。配对页会接管点按，等待旧触点抬起，配对结束后返回原页面。配对号码只保留在当前界面的内存中。

## 圆屏文字覆盖

菜单使用简体中文，护符沿用手绘繁体「餃」。界面字和正文使用 Noto Sans CJK SC 2.004 静态子集。正文含 7,769 个码位，覆盖基本拉丁及常用符号、GB 2312 一级汉字、JIS X 0208 第一级汉字、常用平片假名和 KS X 1001 的 2,350 个韩文音节。非覆盖字显示为 `□`，超出可见行数的文字用省略号截尾，两种情况都会提示「全文见手机」。

[中日预览](../../../docs/media/host-ui-preview-chat-sample-ja.png) · [中韩预览](../../../docs/media/host-ui-preview-chat-sample-ko.png) · [九屏预览](../../../docs/media/host-ui-preview-contact.png)

## 重新生成素材

固件编译直接使用已保存在 `assets/` 中的素材。修改字号、字库覆盖或护符尺寸时，可运行以下命令。所用上游文件为 [NotoSansCJKsc-Regular.otf 2.004](https://raw.githubusercontent.com/notofonts/noto-cjk/Sans2.004/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf)。

```text
python -m pip install Pillow==13.0.0 fonttools==4.69.1
npm install --prefix ./jz-font-tools lv_font_conv@1.5.3 @resvg/resvg-js@2.6.2
NODE_PATH="$PWD/jz-font-tools/node_modules" python firmware/components/jz_ui/tools/make_assets.py /path/to/NotoSansCJKsc-Regular.otf ./jz-font-tools/node_modules/lv_font_conv/lv_font_conv.js
```

护符使用原创 [餃字 SVG 路径图稿](../../../assets/brand/jiaoziyou-mark.svg)。只需更新共享 PNG 和 168 × 168 RGB565 图像时，运行以下命令。

```sh
NODE_PATH="$PWD/jz-font-tools/node_modules" python firmware/components/jz_ui/tools/make_brand.py --skip-ios
```

在 PowerShell 中，先运行 `$env:NODE_PATH = (Resolve-Path ./jz-font-tools/node_modules).Path`，再运行对应命令的 `python` 部分。`jz_producer-icon.png` 是已批准出品画面的 A 图标裁切，固件使用其 RGB565 版本。品牌图稿及出品标识的权利由 ALVIN EDGE CLOUD 保留。字体衍生素材附 [SIL Open Font License 1.1](assets/OFL.txt)。

## 宿主复测

用 CMake、GCC 和 LVGL 9.5.0 源码运行无窗口复测。测试在内存中的 RGB565 帧缓冲里渲染固件界面，覆盖显示初始化失败后重试、配对、按压、换号、退出和长文本更新。[LVGL 9.5.0 源码](https://github.com/lvgl/lvgl/releases/tag/v9.5.0)

```text
cmake -S firmware/components/jz_ui/tests/host -B /path/to/ui-host -DLVGL_SOURCE_DIR=/path/to/lvgl-9.5.0
cmake --build /path/to/ui-host --parallel
ctest --test-dir /path/to/ui-host --output-on-failure
```

同一命令运行交互复测和长时压测。长时压测推进 168 小时 LVGL 虚拟时钟并跨过 32 位计时回绕，执行 12,096 次换页、4,032 次配对弹窗循环、20,160 次 512 字节 UTF-8 更新和 128 次显示销毁与重建。它检查实际出帧、重复触点、过期回调，以及显示销毁后堆和定时器是否回到基线。可使用 `ctest --test-dir /path/to/ui-host -R jz_ui_host_endurance -V` 查看压测统计。

直接运行生成的 `jz_ui_host_test`，并传入输出文件路径，可额外保存一张使用号码 `000007` 的测试画面为 PPM。Windows 下可使用 MinGW GCC。遇到 Ninja 的 Unicode 路径错误时，可将源码和构建目录放在 ASCII 路径下复测。真机触控、屏幕和手机系统配对仍需要设备验证。
