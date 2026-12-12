# 星语皮肤工坊 1.0

这是 Nova 插件中心的进程内编辑界面，不生成独立工坊 EXE。需要支持本分支协议的 Windows x64 插件中心及 .NET 10 Desktop Runtime x64。在「插件市场」安装星语皮肤工坊，切至「已安装 → 星语皮肤工坊 → 打开工坊」。不会自动切换主题、读取输入历史或随系统启动。

## 制作一套皮肤

1. 新建使用内置星光模板，或打开现有 `type: theme` 图片包。在「名称与署名」中设置插件 ID 和署名。想与旧版共存，先点「创建独立副本」，再另存文件。
2. 在「框体与留白」更换底图，拖动下方四条切线。切片按原图像素计算，对边总和必须小于原图尺寸。四周留白为内容向外扩展的距离。完整框体包住所有内容；仅主词块模式保留独立备选。
3. 添加透明 PNG，选择锚定边。左右装饰随各自边缘移动，上下可按起点间距重复、均分或拉伸。在预览中直接拖动，或用偏移数值微调。点击图层可替换、复制、删除、调序。最多 16 个装饰；同层靠下的后绘制。
4. 在「字体与颜色」和「间距与圆角」编辑。文本、数字输入后回车或移开焦点确认；点击色块调色。主题色可填 `#RRGGBB` 或 `#RRGGBBAA`，拼音和分隔线只接受 `#RRGGBB` 或留空。字体不打包，目标电脑需安装相应字体。
5. 预览复用 NovaRenderer，提供单字母、横排候选、整句展开、向上展开、内容限宽和四档缩放。青色虚线是内容安全区，紫框为选中装饰。取消「适应画布」可检查原始像素。Ctrl+Z / Ctrl+Y 撤销和重做，Ctrl+O 打开，Ctrl+S 导出。
6. 导出将以 UTF-8 重建配置、重新生成 SHA-256 清单，调用 Nova 插件和图片加载校验器，写入同目录临时文件并回读成功后才替换目标。双击导出的 `.novaplugin` 在 Nova 插件中心导入并启用，再在设置中选择外观。没有静态皮肤功能的旧版只显示基础主题。

通过 Nova 插件市场安装额外导入器。工坊「导入扩展」只列出已启用且依赖满足的插件。要停用工坊，请先停用依赖它的导入器；要卸载工坊，请先卸载导入器。导出物不受影响。旧版独立工具的规则目录不会被读取。

## 支持范围

打开的是含 `manifest.yaml`、`theme.yaml` 和 `skin.yaml` 的 v1 静态图片主题，不支持脚本、扩展设置或纯色主题。包内只有单层 PNG、YAML、TXT、MD，最多 64 项，归档及解包上限均为 12 MiB。图片限制遵从皮肤引擎。保留附带说明文件，不保留 YAML 注释与原始排版。请只分享自己拥有分发权的作品。

工坊包为 `type: studio`，`studio.yaml` 提供模板、布局和调色板。`type: importer` 包使用 `importer.yaml` 声明 ZIP + INI 映射。清单 `requires` 必须是 `nova-skin-studio`；`api_version` 必须为 1；`min_studio` 不得高于已启用工坊的版本。`suffix`、`config`、`order` 描述格式、配置文件和颜色顺序。必填映射 `frame` 指向 PNG/BMP 名，`horizontal`、`vertical` 指向「模式,起始宽,末端宽」。均为 `节名/键名`，不是表达式。市场包不能携带 DLL、EXE、脚本或命令。

## 从源码构建

先按本分支构建 x64 NovaPlugins.exe。在仓库根目录的 x64 MSVC 开发者命令提示符运行 `NovaSkinStudio\build.cmd <nova-ui根目录>`。使用与当前前端一致的 nova-ui 源码（测试为 v1.0.6，需 include 和 src）、Windows SDK 和 .NET 10 SDK。私有宿主输出到 `build\market\studio-host`，只由插件中心加载，不注册到系统。可设置 `NOVA_DOTNET_HOST` 指向 SDK 的 `runtimes\win-x64\native`。

运行 `python studio-extensions\pack.py` 将工坊和导入器分别打包到 `build\plugins`。打包安装程序时将 `NOVA_STUDIO_HOST` 设为上述私有宿主目录的绝对路径。也可将 `studio-host` 放在插件中心可执行文件旁，依次导入工坊包和导入器包。本分支扩展了 Windows 清单类型，原版客户端及官方市场校验器尚不支持这两种新类型；导出的普通主题包仍兼容原协议。

离屏回归：先执行上述构建，再运行：

```bat
dotnet publish NovaSkinStudio\NovaSkinStudio.csproj -c Debug -p:StudioTests=true -o build\studio-test
dotnet build\studio-test\NovaSkinStudio.dll --test
```

可按顺序附加三个本地路径：原生图片包、导入规则、与该规则相符的原始归档。无参数时只使用合成素材。结果写到 `build\studio-test\results`，不会把测试扩展装入用户目录。离屏测试覆盖原生预览、编辑历史、图层定位、校验、包往返；系统文件对话框与真机跨屏操作仍需人工验收。
