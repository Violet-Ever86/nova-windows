# 静态图片皮肤 v1（Windows 开发分支）

本文只描述当前可用的文件格式和加载行为。用图形界面制作皮肤见[工坊使用说明](../NovaSkinStudio/README.md)；接手开发、排查主题未生效或了解下一轮计划见[开发路线与验收](custom-skin-roadmap.md)。

## 制作与安装

从一个能通过校验的 `type: theme` 插件开始。保留 `theme.yaml`（字体、文字、配色、间距）和 `manifest.yaml`（身份、版本、文件摘要）。将 `skin.yaml` 与 PNG 放在同一层，不能有子目录。支持基础主题但不支持图片扩展的旧版只绘制基础主题。删除 `skin.yaml` 及附图并重新生成清单、封包即可恢复纯色主题。

示例：假设 `frame.png` 是 24×24、中央可拉伸的底图，`left.png`、`right.png`、`star.png` 为透明背景装饰。没有某个素材就删除对应行。

```yaml
version: 1
layout: layered
frame: frame.png
slice: [8, 8, 8, 8]
padding: [28, 1, 60, 1]
pinyin: "#8F26B7"
divider: "#A79089"
decorations:
  - {image: left.png, side: left, mode: start, width: 64, x: -26, y: -36}
  - {image: right.png, side: right, mode: center, width: 149, x: 88, y: -22}
  - {image: star.png, side: top, mode: repeat, width: 10, spacing: 48, y: -7}
  - {image: star.png, side: bottom, mode: center, width: 16, y: 8, opacity: 80}
```

手工制包时，使用[官方打包工具](https://github.com/nova-ime/nova-plugins/blob/main/scripts/novaplugin.py) 依次执行 `python novaplugin.py seal my-theme`、`python novaplugin.py pack my-theme my-theme.novaplugin`、`python novaplugin.py check my-theme.novaplugin`。目录名必须与插件 ID 一致。编辑 PNG 后须重新生成摘要、封包并导入。工坊导出的 `.novaplugin` 已包含清单和图片，不需要再手工打包；单独复制基础主题 YAML 不会带走图片。

**工坊作品直接应用，无须安装主题插件。** 在工坊打开图片包，点击「应用皮肤」保存并切换；「我的皮肤」可切换已保存的版本。停用或删除正在使用的作品会恢复「默认」（跟随系统，保留浅色／深色选择）。旧市场主题仍可在插件中心启用，再从「设置 → 外观 → 主题」选用。

若只看到配色，检查 `theme.yaml`、`skin.yaml`、`manifest.yaml` 和引用的 PNG 是否来自同一目录，摘要是否匹配。若画面有图案却没有可移动图层，先看 `decorations`：已经画进 `frame.png` 的内容属于底图，不是独立装饰。

## 格式

使用与 Nova 插件清单相同的 UTF-8 YAML 子集。每件装饰必须写成单行内联映射，键名区分大小写。尺寸与偏移为整数，除切片外按 96 DPI 逻辑单位计算。绘制顺序为背景装饰、框体、前景装饰、分隔线、原生内容；同层按声明顺序。

- `version: 1`、`frame`、`slice` 必填。`slice` 是左、上、右、下四条边的原图像素宽度。对边之和必须小于对应图像尺寸。目标框太窄时等比缩小相对两边。
- `layout` 默认 `classic`，覆盖整个原生布局；`layered` 以主词块及拼音定位，允许备选向外展开。多行折返时，位于主词块之间的备选仍在框体内。装饰不改变换行和候选数量。
- `padding`（左、上、右、下）向外扩展底图，每边 0–256，默认 0。让图案落在留白里，尤其要检查单字母和最短候选。屏幕边缘优先裁剪装饰，保留原有文字位置。
- `pinyin`、`divider` 为可选的 `"#RRGGBB"`。不指定时沿用原生文字色、不绘制分隔线。已选中的预编辑片段保留其原生高亮。
- `decorations` 可省略。每项必填 `image` 和 `side`；`side` 可取 `left`、`right`、`top`、`bottom`。图贴框内侧，`x`、`y` 再向右、向下偏移，允许 -512 至 512。`width` 默认原宽，保持比例，宽高均不得超过 512。`opacity` 是 0–100 的百分比。`layer` 可取 `background` 或 `foreground`（默认）。
- `mode` 默认 `center`。左右边沿纵轴、上下边沿横轴对齐，可取 `start`、`center`、`end`。仅上下边另支持 `repeat`（起点固定，`spacing` 是 4–2048 的起点间距，默认 64，最多 128 次）、`space-between`（`count` 为 2–64，默认 3，过窄时减少数量）和 `stretch`（拉伸到整条边）。

## 运行边界

单份配置最大 16 KiB，至多 16 项装饰；PNG 合计不超过 8 MiB、解码总量不超过 4194304 像素、每张单边最多 2048 像素。只读清单中登记的包内普通文件，校验 SHA-256，不加载脚本。扩展解析失败时渲染器回到 `theme.yaml`；插件中心仍可提前拒绝清单不匹配的整个包。渲染器按主题实例缓存解码像素，绘图目标切换时重建位图。

## 复测

在 x64 MSVC 开发者命令提示符中运行 `nova\tests\skins\run.bat <nova-ui 目录>`。该目录需包含 `include/nova_ui.h` 和 `src` 下的 `layout.cc`、`model.cc`、`model.h`、`theme.cc`，与上游 [nova-ui v1.0.6](https://github.com/nova-ime/nova-macos/tree/v1.0.6/nova-ui) 一致。测试用独立的合成 PNG，不需要搜狗素材或安装输入法。

离屏测试不代表桌面实装。仍需在前台编辑器验证跨屏、四角裁剪、窗口焦点与跨进程点击穿透。当前窗口仅对新增边距返回 `HTTRANSPARENT`，不能保证所有应用的透明区域都能穿透。
