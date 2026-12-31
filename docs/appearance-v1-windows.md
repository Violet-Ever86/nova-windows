# Windows 外观 v1 本地联调

候选窗使用 nova-ui 的 v2 排版。Windows x64 主机在输入会话建立、取得焦点或切换皮肤时预热当前主题。静态组件沿用 ABI 5，动效组件沿用 ABI 1。新增接口独立查询，普通主题、Win32 和 GDI 继续使用基础样式。首次输入早于预热完成时先显示文字，资源到达后补画，按下候选期间推迟到松开时。外扩按屏幕可用区域裁剪，DPI 坐标虚拟化时限制在原有内容窗口。

## v2-pre 资源管理

- 当前主题的识别依据是主题版本、路径和窗口。切换时取消旧请求和旧检查点。一个视图最多并发两次解码，排队时只保留最新请求。工作线程使用原有组件加载入口解析并校验数据。可选的两个 Assets 接口允许同一实例共享已验证的 PBGRA 像素，保持各自的尺寸和总量限制。
- 窗口线程通过可选的 `NovaSkinGetDeviceApi` 和 `NovaMotionGetLifecycleApi` 准备与回收设备位图。资源就绪消息不主动显示窗口，不持有输入内容。设备丢失优先保留 CPU 素材和播放状态，在新目标上重建设备资源。
- 隐藏时关闭动画定时器，暂停场景，清除本次键入、选中和命中几何。循环动画按已显示时间推进。重新输入时根据当前布局和设备重新定位，不补算后台帧。各效果的分配见[生命周期注册表](../NovaMotionRenderer/Lifecycle.h)。
- 空闲时，失焦 30 秒回收已支持该接口的组件设备资源。累计空闲 5 分钟、收到内存紧缩消息或在生命周期检查点检测到低内存时，释放素材和加载任务。兼容的动效组件通过 `NovaMotionGetCheckpointApi` 将单份最多 4 KiB 的环境快照保存在主机进程内。重新聚焦可重新预热，切换主题、关闭进程后不保留快照。
- 老组件缺少扩展时仍能按原接口加载和绘制。旧版静态组件在完全回收时释放位图，旧版动效组件不承诺环境续播。不要把生命周期参数写入皮肤，也不要在主机中识别具体作品。

设置页允许先看词块树、列表和向上展开效果。点击应用才更改选择。插件中心校验预览图并提供可选组件补装。缺少组件或图片校验失败时使用基础主题。安装包新装默认不选图片组件，跳过时保留本机离线副本。

## 1.0.6.3 发布前检查：社区工具入口

优先随 Beta.10 之后的下一版 Windows 测试版提供；如果不再发布测试版，则随 1.0.6.3 正式版提供。发布说明中写清入口位置和平台限制。只提供[作者发布页](https://github.com/Violet-Ever86/Nova-skin-studio/releases)入口，不在安装包或市场索引中收录工坊程序和示例皮肤。

- [ ] 在 Windows 测试账户打开「插件中心」的「插件市场」，确认左下角显示「星语皮肤工坊下载页（仅限 Windows x64）…」。在 100%、125%、150%、200% 缩放下检查最小窗口，按钮不遮挡插件列表、打开文件夹和提交插件按钮。
- [ ] 切到「已安装」时入口隐藏。返回市场后，即使索引加载失败或搜索无结果，按钮仍可用，插件数量不变。
- [ ] 取消确认不打开浏览器；确认后只打开作者的 GitHub Releases 页面，不自动下载、安装或更改主题。检查随包帮助中的入口说明。

## 共享源码与失败回退

CI 与 Release 默认使用 `nova/shared-macos.sha` 中的完整提交号。升级共享外观接口时同步更新该文件，并重新跑三端插件校验与下方复测。手动指定 `macos_ref` 时，打包阶段复用编译时解析出的同一提交。使用 `nova/package.sh` 本地构建时，请将 `NOVA_MACOS_DIR` 指向对应的 macOS 源码与构建产物。

图片解码、组件加载或 COM 初始化失败时，候选文字继续使用基础样式。失败任务不触发重绘，不随每次按键重试。组件补装通知重置渲染器后，同一主题可以重新加载。静默安装烟测检查组件 DLL 和离线副本恰好存在一份。

## 在隔离环境复测

按本仓库的构建流程准备 nova-macos 同版本的 nova-ui，包含 `nova_skin.h` 和 `skin_plan.cc`。在 x64 Native Tools 终端配置 BOOST_ROOT，并完成 Release 版 WeaselUI 和 WeaselIPC 构建。下列示例假设工坊在相邻目录。将工坊的 layered.novaplugin 作为 ZIP 解压到空的临时目录，并将 LAYERED 指向包含 theme.yaml 的那一级。

```bat
set "FIX=..\Nova-skin-studio\tests\fixtures"
call NovaSkinRenderer\build.cmd
call WeaselUI\tests\skin-host.cmd output\NovaSkinRenderer.dll "%FIX%\grid-lamp" "%LAYERED%"
call WeaselUI\tests\panel-mask.cmd output\NovaSkinRenderer.dll "%LAYERED%"
call WeaselDeployer\tests\appearance.cmd "%FIX%\appearance-v1" ".verify\appearance" output\NovaSkinRenderer.dll
```

宿主测试使用真实的线程池、DirectWrite、WIC 与 D2D，替换安装路径查询并控制后台回调时序。隐藏面板测试检查空帧计时器、外扩区域与命中。外观页测试使用临时目录和独立的注册表测试键，测试目标版本设为 1.0.7。传入 DLL 时另查异步预览及上下展开。测试不替换系统输入法。

实机验证仍需要配套的 librime 运行库、实际安装流程以及跨应用和混合 DPI 的前台输入。
