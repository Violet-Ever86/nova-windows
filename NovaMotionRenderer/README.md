# Windows 可选动效组件

适用于 x64 Direct2D 候选窗与外观预览。新装时可勾选「安装动效组件」，也可在插件中心导入带动效的主题后离线补装。未安装时保留普通主题和已选装的静态图片。32 位应用和 GDI 继续使用基础样式。关闭 Windows 动画时只画静止帧。

## 开发

与 nova-windows 同级放置 nova-macos，检出 nova/shared-macos.sha 记录的提交。标准 win-setup 构建会同步 nova-ui 源码，独立编译 NovaSkinRenderer.dll 和 NovaMotionRenderer.dll。两个组件的安装开关互不依赖。插件包只携带清单、主题和素材。

在 x64 Native Tools 命令行中可单独生成组件。

~~~bat
NovaMotionRenderer\build.cmd output ..\nova-macos\nova-ui
~~~

共享规范见 nova-macos/nova-ui/schema/effects.md。动效字段位于 motion.novafx。宿主只在可信安装目录加载模块，沿用皮肤加载队列。模块复核清单和素材摘要，再调用共享内核预检。WIC 在工作线程一次解码，渲染线程按目标缓存 D2D 位图。隐藏时取消计时，换主题时释放旧状态。每次只请求下一次重绘，间隔至少 34 毫秒。

## 验证

构建 Release 后，将工坊仓库放在同级，设置 BOOST_ROOT。下面的命令会检查实际 Direct2D 输出、命中区、异步加载和主题缓存。第二条命令也可传入解压后的混合皮肤目录，要求包含与方格灯相同的边框和 motion.novafx，以检查显示、隐藏和再次显示。

~~~bat
WeaselUI\tests\skin-host.cmd output\NovaSkinRenderer.dll ..\Nova-skin-studio\tests\fixtures\grid-lamp
WeaselUI\tests\panel-mask.cmd output\NovaSkinRenderer.dll ..\Nova-skin-studio\tests\fixtures\grid-lamp\grid-lamp-static
WeaselDeployer\tests\appearance.cmd ..\Nova-skin-studio\tests\fixtures\appearance-v1 "" output\NovaSkinRenderer.dll
~~~
