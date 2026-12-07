# 主题系统

> **状态**: 已实现 · 本文描述**当前**结构与取舍; 具体字段/函数以代码为准
>
> **相关文档**: [架构设计](ARCHITECTURE.md) · [使用说明](USAGE.md) · [音频后端](AUDIO_BACKEND.md)

## 1. 为什么用 QStyle 而不是 QSS

QSS 只能改颜色与边框, 滚动条、滑块、菜单这类控件的几何与绘制仍由样式引擎决定, 往往要写大量
`::handle` 之类选择器去覆盖; 而且 QSS 与 Qt 的调色板是两套体系, 深色模式下容易一处生效一处不生效。
本项目改为**子类化 `QProxyStyle`**: 所有颜色与尺寸来自同一个 `ThemePalette`, 绘制覆写集中在
一个文件里, 其余行为委托给基础样式(Fusion)。

## 2. 结构

```
PluginManager (内建注册 + 外部 .so 加载)
      │  IThemePlugin::create_palette()
      ▼
  ThemePalette ──────────────┐ (唯一数据源: 颜色 + 尺寸 + 明暗标记)
      │                      │
      ▼                      ▼
WusicProxyStyle        ThemeManager (发现 / 切换 / 持久化)
      │                      │
QApplication::setStyle()     └─ IConfigurable: WusicPlayer.json 的 theme 段
      │
      ▼
   所有控件 repolish 并重绘
```

- **`ThemePalette`** —— 纯数据结构, 整个主题系统唯一的数据源。
- **`WusicProxyStyle`** —— `QProxyStyle` 子类, 读取调色板绘制控件; 未覆写的部分交给 Fusion。
- **`IThemePlugin`** —— 主题插件接口(`create_palette`), 内建与外部主题都走这条通路。
- **`PluginManager`** —— 负责插件登记/加载; 内建主题以 `BuiltinThemePlugin` 形式注册。
- **`ThemeManager`** —— 单例: 查询可用主题、应用主题、持久化选择与图标模式。
- **`ThemeService`** —— 为设置界面提供"重新扫描外部插件"等入口。

主题管理器**不**自己加载 `.so`: 它只向 `PluginManager` 查询, 因此"内建"与"外部"主题在
应用路径上完全一致。

## 3. 三种主题来源

- **系统主题** —— 直接使用 `QStyleFactory` 提供的平台样式(如 `Fusion`、`Windows`),
  键名可通过 `ThemeManager::system_themes()` 查询后应用。
- **内建主题** —— 编译进程序的调色板, 由组合根包装成 `BuiltinThemePlugin` 注册进 `PluginManager`。
  当前提供 Wusic Dark / Wusic Light 两套。
- **外部主题** —— 实现 `IThemePlugin` 的动态库, 放在可执行文件旁的 `plugins/themes/` 下;
  设置界面提供"重新扫描"入口, 无需重启即可发现新插件。

## 4. ThemePalette

一份调色板分成三组字段, 外加元信息:

- **元信息**: 名称、作者、`is_dark`(供图标明暗与主题列表展示使用)。
- **QPalette 角色**: 窗口/文本/输入框/选中/提示等标准角色, 直接映射到 `QPalette`。
- **语义颜色**: 侧栏、控制栏、菜单栏、分隔条、滚动条、进度条、列表 hover/选中、边框等,
  只在 `WusicProxyStyle` 里使用, 因为 Qt 没有对应角色。
- **尺寸参数**: 按钮/面板/菜单圆角、滚动条宽度与手柄、滑块轨道与手柄、分隔线宽度、标签栏高度。

要点是**所有值都从调色板读取** —— 样式里不出现魔法数字, 换主题只换数据。

## 5. WusicProxyStyle 的职责

覆写集中在四类入口, 其余一律委托给 Fusion:

- **`standardPalette()` / `pixelMetric()`** —— 把调色板与尺寸参数暴露给 Qt;
- **`drawControl()`** —— 按钮、菜单栏背景、标签页等控件级绘制;
- **`drawPrimitive()`** —— 列表项 hover/选中、框架边框、焦点框等元素级绘制;
- **`drawComplexControl()`** —— 滑块、下拉框、微调框等复合控件;
- **`polish()`** —— 统一开启列表交替行等控件属性。

完整覆写清单以 `src/core/theme/wusic_proxy_style.cpp` 为准, 本文不复述。

## 6. 运行时切换

应用主题最终落到 `QApplication::setStyle()`: Qt 会对现有控件先 `unpolish()` 再 `polish()`,
并触发重绘, 因此切换是即时的, 不需要重启。`ThemeManager` 在切换后发出 `sgn_theme_changed()`,
供需要按主题变化刷新自绘/图标的地方订阅。

## 7. 图标明暗

图标不在调色板里, 而是准备 light / dark 两套资源, 由"当前主题是否深色"选择。
图标模式可独立于主题配置: `auto` 跟随主题, `light`/`dark` 强制指定
(`ThemeManager::effective_icon_is_dark()` 给出最终结果, `utils::icon::colored_icon_path()`
按结果拼资源路径)。

新增彩色图标时, light 与 dark 两个资源目录各放一份, 并在资源清单里注册; 否则另一种模式下会缺图。

## 8. 持久化

`ThemeManager` 实现 `IConfigurable`, 保存在 `WusicPlayer.json` 的 `theme` 段:
主题**来源**(system/builtin/external)、主题名称、图标模式。启动时由配置加载恢复;
来源与名称分开存, 因此同名主题在不同来源下不会互相覆盖。

## 9. 扩展

新增内建主题: 准备一份 `ThemePalette`(可参考 `builtin/wusic_dark_palette.h`), 由组合根包装成
`BuiltinThemePlugin` 注册 —— 不需要改样式代码。

编写外部主题: 实现 `IThemePlugin` 并编译为动态库放入 `plugins/themes/`。注意只继承接口链
(`IThemePlugin → IBasicPlugin → QObject`), 不要再直接继承 `QObject`, 否则会产生二义的基类。
