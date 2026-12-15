# Windows 可选静态皮肤实验

本分支试验在 Windows x64 候选窗中按需绘制静态图片。皮肤是独立的 `.novaplugin` 主题包，制作时可用星语皮肤工坊，安装和使用时无需工坊。动态皮肤、正式的渲染能力声明和跨版本兼容约定仍待讨论。

## 从主题包到候选窗

1. 基础主题包含 `manifest.yaml` 和 `theme.yaml`。插件中心对校验通过的 `type: theme` 插件检查清单的 `files` 映射。其中列出 `skin.yaml` 即提示需要静态组件。此约定沿用皮肤格式 v1，未新增清单字段。
2. [宿主](../WeaselUI/NovaRenderer.cpp)先通过 `nova-ui` 完成布局。仅当当前主题为 `theme.yaml` 且同目录有普通文件 `skin.yaml` 时，x64 宿主才尝试加载机器注册表 `WeaselRoot` 下的 `NovaSkinRenderer.dll`。主题包不能指定 DLL 路径。Win32 和 GDI 回退路径不绘制皮肤图片。
3. [静态组件](../NovaSkinRenderer/Renderer.cpp)核对基础主题、皮肤描述及引用 PNG 的 SHA-256，用系统 WIC 解码，按 Direct2D 绘制目标缓存位图。最多 16 层装饰，单图边长最多 2048 像素，去重后的 PNG 合计最多 8 MiB 和 4,194,304 像素。组件缺失、版本不匹配或图片校验失败时，仍可显示有效的基础主题。
4. [主题缓存](../include/NovaTheme.h)随主题请求至多每秒检查一次路径和修改时间。相同路径下的清单、皮肤描述或组件修改时间变化也会触发重新加载。静态皮肤还检查 `NovaPluginsGen`，用于识别保留原时间戳的插件更新。不会逐张轮询 PNG，更新图片时应一并更新清单摘要。

### 图片准备与输入交互

普通主题不提交图片任务。首次布局有内容且当前主题有有效的基础配置和皮肤路径时，候选窗先用基础样式排版，无需等图片。系统线程池负责打开组件、校验摘要和解码 PNG。主题选择、元数据轮询、文字布局和首次创建 Direct2D 位图仍在界面线程。无窗口的测试调用可以同步打开组件。

每个渲染器最多有两个后台回调，等待队列只保留最后一次请求。重置与销毁会丢弃接收结果的对象，正在解码的工作可以自行结束。主题对象、路径或窗口发生变化也会换掉接收对象。工作线程持有宿主模块引用直至回调返回，避免 TSF 宿主提前卸载。成功时只向候选窗发送无参数通知。面板只接收自己的当前结果，旧通知不能带入旧视图或旧图片。提交失败、缺组件或解码失败会保留基础样式，等待修订变化或下一次新会话。

图片就绪时，隐藏窗口等再次显示后处理，已按下候选时等到松开再处理。单独为图片就绪而刷新时保留悬停，不延后输入空闲计时。面板沿用建立文字锚点时的线程 DPI 上下文，防止直接调用和窗口消息混用坐标。逐显示器 DPI 感知时按工作区裁剪外扩，其他或无法判定的环境将图片限制在原窗口内。后者可能裁掉框边和装饰。

外扩装饰应允许点击下方应用。仅在 `WM_NCHITTEST` 中返回 `HTTRANSPARENT` 时，另一个进程的底窗可能收不到鼠标消息。面板继续用 DirectComposition 绘制，另外用分层窗口的逐像素透明度限定输入区域。原内容矩形的 alpha 为 1，外部为 0。窗口大小和内容矩形都相同时复用上次结果。超过 4,194,304 个物理像素或创建失败时裁掉外扩。切回普通主题或进入 GDI 回退时撤销分层样式。

### 私有接口 ABI 2

[Api.h](../NovaSkinRenderer/Api.h) 定义唯一导出入口 `NovaSkinGetApi(2)`。此版本号与 `skin.yaml` 的 `version: 1` 各自独立。后台线程初始化 COM 后调用 `open`，只向视图移交 CPU 数据。从首次 `arrange` 开始，`paint` 和 `close` 都由对应视图的绘制线程执行。关闭会话后释放 DLL 引用。

- `arrange` 只接收宿主汇总的 `Geometry`，包括内容宽高、边距、候选行上下界、主行右界、有无词块和展开方向。候选文字、输入串、命中列表和选择操作都留在宿主。组件可单独构建，无需 `nova_ui.h`。
- `Layout` 以 96 DPI 逻辑单位返回框体、额外四边空间及可选的拼音和分隔线样式。[面板](../WeaselUI/WeaselPanel.cpp)先定位原始内容，再按工作区裁剪装饰边距。宿主保留原始命中矩形，命中测试时扣除内容偏移。
- `paint` 借用宿主的 Direct2D 目标，依次绘制后景、九宫格框体和前景。随后宿主绘制文字等内容并结束绘制。组件不启动计时器。

## 安装时选装与稍后补装

[NSIS 安装脚本](../output/nova.nsi)在打包时检测到组件才显示「安装静态皮肤组件」。新装默认不勾选。升级时根据旧安装目录中 DLL 是否存在预选，静默安装沿用相同判断。

| 用户选择 | 安装目录内的结果 |
| --- | --- |
| 勾选 | 版本目录根部有 `NovaSkinRenderer.dll`，按需加载。 |
| 不勾选 | 同一份文件存为 `components\NovaSkinRenderer.payload`，供离线补装。仍占用磁盘空间。 |

[插件中心](../NovaPlugins/NovaPluginsAppWindow.cpp)在缺少组件且可补装时，会在本地导入、市场安装或更新可用的静态主题后询问是否补装。批量更新结束后统一询问，默认选「否」。稍后可在「已安装」的主题详情中选择「补装皮肤组件」。

[补装逻辑](../NovaPlugins/StaticSkinComponent.h)只从同一安装版本的本地副本取文件。它检查插件中心所在目录、注册表安装路径和 64 位 Program Files 下的 `Nova\nova-<版本>` 目录结构，通过 Windows 文件操作移动并改名，可能触发管理员授权。成功后通知服务。拒绝、取消或失败时仍可使用基础样式。缺少离线副本或安装位置不受支持时，可重新运行含组件的安装包并勾选。

## 无需安装的离屏复测

在 Visual Studio 2022 的 x64 Native Tools 命令提示符中进入本仓库根目录，准备 C++17 工具链和 Windows SDK。仅编译 DLL 可运行 `call NovaSkinRenderer\build.cmd`，产物为 `output\NovaSkinRenderer.dll`。

以下命令将测试产物写到 `.verify`。假设同级目录有 `Nova-skin-studio` 的「方格灯」测试数据和与客户端匹配的 `nova-macos\nova-ui` 源码。已有本地副本时可调整前两行路径。

```bat
set "GRID=%CD%\..\Nova-skin-studio\tests\fixtures\grid-lamp"
set "UI=%CD%\..\nova-macos\nova-ui"
set "OUT=%CD%\.verify\static-renderer"
set "EXPORT="
call NovaSkinRenderer\build.cmd "%OUT%" "%GRID%" "%EXPORT%"
call WeaselUI\tests\skin-host.cmd "%OUT%\NovaSkinRenderer.dll" "%GRID%" "%EXPORT%" "%UI%\include" "%UI%\src"
```

两条 `call` 命令都应返回 0。宿主脚本的第 5 个参数也可指向匹配的 x64 静态库 `nova-ui.lib`。若已通过完整构建准备好本仓库下的 `nova-ui\include` 和 `nova-ui\src`，可省略第 4、5 个参数。

如需联测工坊，打开未经修改的「方格灯」，将「静态图片皮肤」导出到新文件。用 ZIP 工具解包到空目录，将 `EXPORT` 设为该目录的绝对路径，确认其根部有 `skin.yaml`，再重跑两条 `call` 命令。

- [组件测试](../NovaSkinRenderer/RendererTest.cpp)覆盖短、长、上下展开、指定高度和极小框体六种布局，以及透明像素、绘制目标切换、资源缺失、损坏和摘要不符。传入导出目录后，额外比较 100%、125%、150%、200% 下同一短布局的全部像素，应输出 `Studio grid-lamp export matches reference pixels.`。
- [宿主脚本](../WeaselUI/tests/skin-host.cmd)用测试路径代替机器安装位置，调用实际的 `NovaRenderer` 和 `nova-ui`。检查组件按需加载、卸载、ABI 不兼容、列表和词块上下展开、命中与裁剪，以及丢失图片后的回退。脚本末尾自动运行独立的[主题缓存测试](../WeaselUI/tests/ThemeCacheTest.cpp)。它模拟注册表和时钟，检查补装、原路径更新、主题缺失和恢复，成功时输出 `Theme cache tests passed`。
- [异步测试](../WeaselUI/tests/SkinHostTest.cpp)用事件控制真实线程池回调的先后。比较基础帧与完整图片帧，覆盖调度失败、过期通知、同路径换版、重置、析构，以及连续四次请求只提交两个回调并合并等待项。带工坊导出目录时，整套宿主测试应报告 74 次 D2D/WIC 绘制。

### 候选窗输入区域回归

已构建同一版本的 x64 Release `WeaselUI.lib`、`WeaselIPC.lib` 并设置 `BOOST_ROOT` 后，在上述 x64 命令提示符中运行下列命令。可用第 3 至 5 个参数分别指定静态库目录、nova-ui 头文件目录和测试输出目录。

```bat
call WeaselUI\tests\panel-mask.cmd "%OUT%\NovaSkinRenderer.dll" "%GRID%\grid-lamp-static"
```

[隐藏窗口测试](../WeaselUI/tests/PanelMaskTest.cpp)使用方格灯的外扩几何，覆盖上下展开、服务端和进程内标记。检查加载时的基础窗口、图片就绪后的边距和命中、长短候选交替以及切回基础主题后的原始尺寸。测试保持窗口隐藏，不移动鼠标。

跨进程验收另用可见候选窗覆盖独立进程的测试底窗，在两块屏幕各做向上和向下展开。点击四边外扩区时，底窗应各收到一对按下和松开消息，候选回调应为零。点击候选时，底窗应收不到点击，目标回调一次。底窗设为不激活，逐次核对前台焦点。只查命中返回值或最上层窗口无法确认消息送达。

## 打包和待完成的真实验收

按[Windows 编译环境](../nova/win-setup/README.md) 准备独立构建目录，确保 `%NOVA_ROOT%\nova-windows` 对应本分支。`call nova\win-setup\build.bat` 会构建组件并检查输出。按[发布工作流](../.github/workflows/release.yml) 准备完整的 `output\nova-data` 和其余发布文件后，设置 `set "NOVA_WIN_INSTALL_TEST=0"` 跳过静默安装测试，再运行 `call nova\win-setup\pack.bat 0.0.1 0.0.1.0` 可生成示例版本的安装包。常规打包会检查 DLL 是否存在，启用签名时也会处理它。

离屏测试不覆盖真实安装和桌面交互。发布前请在可还原的 Windows x64 测试环境完成以下验收。

- 分别勾选、跳过选装，检查 DLL 与离线副本的位置。覆盖同版重装、升级、静默升级、文件占用和卸载，确认选择保留且无旧组件误加载。
- 在未安装工坊的机器上导入基础包与静态包，确认仅静态包触发提示。验证拒绝、取消管理员授权、详情页重试、离线补装成功，以及市场安装和批量更新。选择该主题后观察已运行客户端是否刷新。
- 在真实应用中核对上、下展开和多显示器切换。覆盖四档缩放与屏幕边缘，检查候选文字锚点、鼠标选词、装饰区点击和裁剪。复查设备丢失、GDI 回退与 32 位宿主的基础输入。
- 分别使用不感知 DPI、系统 DPI 感知和逐显示器 DPI 感知的宿主。在大图准备期间保持鼠标按下或隐藏候选窗，再松开或恢复。检查同一屏幕像素仍选中原候选，重复通知不触发额外提交，隐藏期间不自行显示。切换输入位置后应能正确重新定位。
- 以相同输入序列比较普通主题、加载中和带图主题的首候选、逐键延迟与实际出字。记录大图切换和释放后的内存，注明绘制后端及交换链提交方式。DLL 卸载和进程私有提交量回到基线需要分开观察。
