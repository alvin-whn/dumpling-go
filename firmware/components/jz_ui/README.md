# 饺子游圆屏界面

组件面向 466 × 466 的 AMOLED，包含启动过场、首页、双向会话和设置自检。`jz_ui_init()` 和 `jz_ui_set_state()` 由固件主任务持有 BSP 显示锁时调用。触控回调只提交事件，由主任务更新设备状态。点按可跳过启动过场。页面切换和启动结束时会等当前触点抬起，再接受下一次点按。首屏的出品标记和护符来源见下文。

在挂件首页点「设置」，可在离线时运行「麦克风录播」和「播放测试音」。试录时可点「结束录音」。设备未能读取电量时显示「电量未知」。

## 圆屏文字覆盖

界面字和正文使用从 Noto Sans CJK SC 2.004 生成的静态子集。正文含 7,768 个码位，覆盖基本拉丁及常用符号、GB 2312 一级汉字、JIS X 0208 第一级汉字、常用平片假名和 KS X 1001 的 2,350 个韩文音节。汉字使用简中版本的字形。非覆盖字显示为 `□`，超出可见行数的文字用省略号截尾，两种情况都会提示「全文见 iPhone」。生僻汉字、日韩扩展字符和 Emoji 的完整显示依赖 iPhone。

## 重新生成素材

固件编译直接使用已保存在 `assets/` 中的素材。修改字号、字库覆盖或护符尺寸时，可运行以下命令。所用上游文件为 [NotoSansCJKsc-Regular.otf 2.004](https://raw.githubusercontent.com/notofonts/noto-cjk/Sans2.004/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf)。

```text
python -m pip install Pillow==13.0.0 fonttools==4.69.1
npm install --prefix ./jz-font-tools lv_font_conv@1.5.3
python firmware/components/jz_ui/tools/make_assets.py /path/to/NotoSansCJKsc-Regular.otf ./jz-font-tools/node_modules/lv_font_conv/lv_font_conv.js
```

护符通过仓库的 [`assets/brand/jiaoziyou-mark.png`](../../../assets/brand/jiaoziyou-mark.png) 生成。`jz_producer-icon.png` 是已批准出品画面的 A 图标裁切，两项素材均按屏幕色彩格式转为 RGB565。品牌图稿及出品标识的权利由 ALVIN EDGE CLOUD 保留。字体衍生素材附 [SIL Open Font License 1.1](assets/OFL.txt)。
