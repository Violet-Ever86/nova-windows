# Windows 可选动效组件

## v2-pre · 生命周期

[效果分配与验收](AGENTS.md) · [首帧对照测试与逐组数据](../docs/benchmarks/v2-pre.2/README.md)

`NovaMotionGetLifecycleApi(1)` 与 `NovaMotionGetCheckpointApi(1)` 独立查询。现有 v1 接口、包格式与摘要校验规则保持不变。没有生命周期接口的旧宿主继续使用按会话计时的路径。

组件在 [Lifecycle.h](Lifecycle.h) 中为通过共享格式校验的命令与图集锚点注册生命周期，按效果分配以下状态。作者通过原有命令及参数选择效果，不需要给素材加字段。

| 类型 | 用途 | 释放或重置 |
| --- | --- | --- |
| `Asset` | 配置、解码像素、合影目标点阵等只读资源 | 关闭组件实例 |
| `Environment` | 累计可见时长、场景随机种子、存活的粒子、上一帧的光晕亮度 | 隐藏时暂停。宿主可在休眠时保留同版本环境快照 |
| `Session` | 本轮进度、阈值、音符组、词块涟漪、选框位置 | 隐藏即清空，新会话从零开始 |
| `Frame` | 本帧绘制路径、裁切、采样结果 | 完成本帧后释放或重新计算 |

图集 `background`、`left`、`right` 无限循环时使用累计可见时长，`plays>0` 与 `stamp`、`glide`、`flight` 重新开始。待机分段仍按本轮输入空闲时间播放。上沿的 `image` 复用静态素材，`blink`、`ripple` 和 `sparkle` 延续环境相位，`pulse`、`meter`、`gather` 和 `wake` 随会话重置。

混合效果分别处理每一类状态。带进度的 `wave` 继续原曲线，清空音符。 `halo` 保留视觉亮度并衰减，丢弃旧按键。 `emit` 仅延续已产生粒子的飞行与限速窗口，新会话不会补放旧输入。恢复时按新布局绘制，暂停期间不追帧。

1. 在工作线程调用 `open`。渲染线程可用 `prepare_device` 提前建立目标相关的位图。首次绘制仍支持按需创建。
2. 隐藏时停止计时器，调用 `suspend`，再清理旧版输入和焦点状态。`trim` 可独立丢弃设备资源，保留 CPU 素材和场景。
3. 若需彻底回收实例，挂起后可使用 `save` 保存 4 KiB 进程内快照。只在相同主题和版本打开新实例后、布局前调用 `restore`。快照不含输入文字、旧布局、计数、事件记录或设备对象，不可写入包或跨主题回放。纯图集的累计可见时长由宿主自己保留。
4. 按当前窗口重新布局，在恢复后的首次动态绘制前调用 `resume`。宿主传入的 `Clock.elapsed_ms` 仅累计可见时长，`Input` 使用新会话的单调时间。系统禁用动画时使用静态回退，不调度后续帧。

扩展新命令时在共享解析器校验参数，再在 `RegisterStage` 或 `RegisterAtlas` 登记类型，补齐绘制分支及 [StageTest.cpp](tests/StageTest.cpp) 的注册、隐藏和重建测试。未登记的命令无法启用对应附件。

## v2-pre · 输入联动

可选入口 `NovaMotionGetStageApi(1)` 处理 `stage.novafx`，与既有背景、选框和定位接口兼容。格式见同一版本共享库的 `nova-ui/schema/stage.md`。插件仍声明 `type: theme`，系统根据通过校验的附件识别动效皮肤。主题包不能指定或加载可执行模块。

上沿联动依赖静态组件提供的外框。宿主只提交逻辑矩形、会话号、累计键入数、会话起始时间和最近一次键入时间。动效组件负责阈值、播放时序和绘制。这个接口不接收输入文本。重复快照不会增加计数，隐藏时调用 reset。缺少接口、顶部留白不足或系统关闭动画时保留静态前景。原有的图集动效依然可单独使用。

可选入口 `NovaMotionGetTypingApi(1)` 复用同一场景和会话。宿主通过 `arrange` 传入布局，绘制正文前再传入正在输入的主词块矩形。手动选中时使用选中块，正常键入时使用插入点前一个字母所在的块。无可用矩形时不补发旧事件。`wake` 在每次键入处留下短暂涟漪，`meter` 的第七个参数设为 `1` 时把计数器居中放在编码行和主词块之间，换行和上下排列变化后重新定位。行间没有空隙时隐藏。原有六参数写法继续使用上沿位置。

五参数 `wave` 保持匀速传播。在末尾同时添加总份数、音符高度和每份需要的键数，即可让粒子沿曲线依次聚成音符。每段输入开始时，组件一次性随机分组并选定每组的符形。单音符占一份，连梁双音符占两份。初始宽度较窄时，双音符出现的概率更高。分组和符形在续打、重绘和换行时保持不变。

例如 `wave 84 86 51 7 13 8 11 2` 共八份，每份两键。抽到 `112121` 时，第 2、4、8、10、14、16 键分别完成一组。双音符先聚成左侧单音，再补齐右侧符头和横梁。达到上限后保持，窗口隐藏时清零。该效果不播放声音。

`halo x y radius releaseMs basePercent peakPercent` 绘制常驻的流动光晕。边界和渐变色随环境播放时间连续变化，中心保留底图细节，外侧柔和淡出。每次键入平滑增亮，连续键入时叠加至亮度上限。停键后按设定时长回落到基础亮度。示例 `halo 61 45 25 1400 32 92` 的亮度范围为 32% 到 92%，回落时间为 1.4 秒。已有的 `pulse` 仍是独立的短时脉冲。

可在 x64 Native Tools 命令行中调用以下命令验证组件。测试会在指定目录生成临时主题，并在 WIC 画布上检查动态帧、计数、回退与重置。

~~~bat
NovaMotionRenderer\tests\run.cmd output\NovaMotionRenderer.dll .verify\stage
~~~

适用于 x64 Direct2D 候选窗与外观预览。新装时可勾选「安装动效组件」，也可在插件中心导入带动效的主题后离线补装。未安装时保留普通主题和已选装的静态图片。32 位应用和 GDI 继续使用基础样式。关闭 Windows 动画时只画静止帧。

## 开发

与 nova-windows 同级放置 nova-macos，检出 nova/shared-macos.sha 记录的提交。标准 win-setup 构建会同步 nova-ui 源码，独立编译 NovaSkinRenderer.dll 和 NovaMotionRenderer.dll。两个组件的安装开关互不依赖。插件包只携带清单、主题和素材。

在 x64 Native Tools 命令行中可单独生成组件。

~~~bat
NovaMotionRenderer\build.cmd output ..\nova-macos\nova-ui
~~~

共享规范见 nova-macos/nova-ui/schema/effects.md。动效字段位于 motion.novafx。宿主只在可信安装目录加载模块，沿用皮肤加载队列。模块复核清单和素材摘要，再调用共享内核预检。WIC 在工作线程一次解码，渲染线程按目标缓存 D2D 位图。隐藏时取消计时，换主题时释放旧状态。每次只请求下一次重绘，间隔至少 34 毫秒。

## 展开方向和图层

beta.15 的 NovaRenderer 将共享布局的完整 panel_rect 和 upward 交给动效组件。组件通过 nova_fx_sample_layout 计算图集取样区和逻辑绘制区。非 viewport 背景和挂件默认使用 84 逻辑像素的固定高度，可用 band_height 覆盖。备选向下或向上超出动效时，超出部分保留主题底色。大图背景可用 viewport=1 沿输入边取景，随面板展开露出更多画面。两种方式都不改变文字、选区或点击范围。

静态组件采用上游 v5 接口，可接收每个词块的几何数据。宿主依次绘制面板底图、背景动效、连接线、部件底图及未替换的底色、选框装饰、选字与文字。静态组件和动效组件各自申请所需的窗口边距，宿主取各侧的最大值。两者可以单独安装。

## 按部位绘制

宿主在 `arrange` 后查询可选接口 `NovaMotionGetTargetApi` 提供的 `select`，只传递布局区域与当前项矩形。老宿主不调用新接口，新组件便跳过指定了 `target` 的附件。老组件遇到新字段会忽略该附件。其余静态外观和兼容附件继续工作。

- `motion.novafx` 使用 `anchor=background` 时可加 `target=main_row`，将固定带或大图视窗限制在主输入区内，按底板圆角裁切。无主词块时该区域为整窗。
- 同一位置也可选 `target=candidate_list`。此时先画普通备选底色和部件贴图，再在备选栏矩形内按词块圆角裁切动效。悬停、高亮、描边、选框装饰和文字位于动效上层。
- `focus.novafx` 可加 `target=current`，在展开栏里跟随当前备选项。没有当前项时清空过渡。省略该字段时仍跟随焦点主词块。

## 验证

构建 Release 后，将工坊仓库放在同级，设置 BOOST_ROOT。下面的命令会检查实际 Direct2D 输出、命中区、异步加载和主题缓存。若提供同目录的动效组件，还会覆盖四种布局的 v2 部件底图与视窗、选框组合，以及向上和向下展开时固定背景的像素边界。定向测试对比两帧像素，检查主输入区、带不透明贴图的备选栏、单个备选项的显示与隐藏，同时核对点击位置、悬停和定时刷新。第二条命令也可传入解压后的混合皮肤目录，要求包含与方格灯相同的边框和 motion.novafx，以检查显示、隐藏和再次显示。

~~~bat
WeaselUI\tests\skin-host.cmd output\NovaSkinRenderer.dll ..\Nova-skin-studio\tests\fixtures\grid-lamp
WeaselUI\tests\panel-mask.cmd output\NovaSkinRenderer.dll ..\Nova-skin-studio\tests\fixtures\grid-lamp\grid-lamp-static
WeaselDeployer\tests\appearance.cmd ..\Nova-skin-studio\tests\fixtures\appearance-v1 "" output\NovaSkinRenderer.dll
~~~

## 候选框装饰

focus.novafx 可单独存在，也可以搭配 motion.novafx。两者都由动效组件处理，与静态框体的 skin.yaml 互相独立。动效组件通过单独的 NovaMotionGetFocusApi 入口声明选框支持，旧版动效组件仍可绘制背景。每个附件独立检查摘要、类型和解码结果。

排版完成后，宿主把 nova_ui_layout_focus_box 对应的矩形交给组件。装饰覆盖选中底色，选字反色、光标和文字保持在上层。没有选中项或刚隐藏时清除上一次移动状态。两个附件共用一个重绘计时器，取最先到期的帧。测试覆盖单独安装选框、与背景组合、摘要不一致、切词、禁用动画和边界裁切。
