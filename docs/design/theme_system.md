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

两类插件、统一主题呈现:

```
Qt QStylePlugin  ──> QStyleFactory::create(key) ──> 完整 QStyle
(styles 目录)             style_key 模式              └─ 不包装、不叠加调色板/QSS

IThemePlugin     ──> create_palette() ──> ThemePalette(纯数据)
(内置/外部主题插件)   ├─ 参数校验/默认值回退(theme_validation)
                      └─ WusicProxyStyle(基础样式固定 Fusion)

ThemeManager ──> 统一 ThemeEntry(kind + id + name + author + is_dark)
                 ├─ 查询: themes()
                 ├─ 应用: apply_theme(kind, id) / apply_stored_theme()
                 └─ 持久化: WusicPlayer.json 的 theme 段(kind + id + icon_mode)
```

- **`ThemePalette`** —— 主题插件与内置主题的唯一数据描述(公共头
  `include/plugin/theme/theme_palette.h`): `QPalette` 角色 + 语义颜色 + 受限尺寸参数 +
  `is_dark` + `schema_version`。名称/作者等元信息来自 `IBasicPlugin`, 不在调色板中重复。
- **`WusicProxyStyle`** —— `QProxyStyle`(基础样式固定 Fusion) 子类, 读取校验后的 `ThemePalette`
  绘制控件; 未覆写的部分交给 Fusion。
- **`IThemePlugin`** —— 主题插件接口(`create_palette`), 只提供纯数据; 内建与外部主题都走这条通路。
  接口 IID 保持 `com.wusicplayer.IThemePlugin/1.0`。
- **`BuiltinThemePlugin`** —— 把编译进程序的 `ThemePalette` 包装为内建主题插件,
  通过 `PluginManager::register_builtin()` 登记; 始终可用, 作为兜底主题。
- **`ThemeManager`** —— 单例: 统一收集三类主题、按 `kind + id` 应用、持久化选择与图标模式、
  解析失败时的内建主题回退。
- **`ThemeSettingsModel` / `ThemeService`** —— 设置界面展示统一主题列表、按类型过滤并应用;
  `ThemeService` 负责重新扫描外部主题插件。
- **`PluginManager`** —— Wusic 插件登记/加载(内建 + 外部 `.so`), 扫描时排除 Qt 样式目录 `styles/`。

主题管理器**不**自己加载 `.so`: 主题插件只向 `PluginManager` 查询, 因此"内建"与"外部"主题
应用路径一致; `QStylePlugin` 则交给 Qt 的 `QStyleFactory` 标准发现机制。

## 3. 三类可选主题

- **Qt 样式(`ThemeKind::QtStyle`)** —— `QStyleFactory::keys()` 提供的样式键:
  Qt 内置样式(如 `Fusion`、`Windows`)和 `QStylePlugin`。样式插件放在主程序旁的 `styles/`
  (windeployqt 默认布局, Qt 默认 libraryPaths 会自动发现)或 `plugins/styles/`
  (`main` 启动时把 `<app>/plugins` 加入 Qt library path)。
  应用时直接 `setStyle` + `setPalette(style->standardPalette())`, **不包装 `WusicProxyStyle`、
  不叠加项目调色板或全局 QSS**。`is_dark` 通过标准调色板窗口底色亮度启发式判断
  (`QCoreApplication` 环境下无法创建样式, 视为 `false`)。
- **内建主题(`ThemeKind::Builtin`)** —— 编译进程序的调色板, 由组合根包装成
  `BuiltinThemePlugin` 注册; 当前提供 Wusic Dark / Wusic Light。始终存在, 用于跨平台一致性与兜底。
- **主题插件(`ThemeKind::WusicThemePlugin`)** —— 实现 `IThemePlugin` 的动态库, 放在
  `<app>/plugins/` 下(递归扫描, 但排除 `plugins/styles/`), 设置界面提供"重新扫描"入口;
  插件只提供纯数据描述, 不接触 `QStyle` 绘制与外部资源。

## 4. ThemePalette 与校验

一份调色板分成四组字段:

- **数据版本**: `schema_version`(`kWusicThemeSchemaVersion`), 用于后续增删样式参数时判断兼容性;
  与 `IThemePlugin` 接口版本号独立(接口保持 1.0)。
- **明暗标记**: `is_dark`(供图标明暗与主题列表展示使用)。
- **QPalette 角色**: 窗口/文本/输入框/选中/提示等标准角色, 直接映射到 `QPalette`。
- **语义颜色**: 侧栏、控制栏、菜单栏、分隔条、滚动条、进度条、列表 hover/选中、边框等,
  只在 `WusicProxyStyle` 里使用, 因为 Qt 没有对应角色。
- **尺寸参数**: 按钮/面板/菜单圆角、滚动条宽度与手柄、滑块轨道与手柄、分隔线宽度、标签栏高度。

要点是**所有值都从调色板读取** —— 样式里不出现魔法数字, 换主题只换数据。

`core/theme/theme_validation` 对插件返回的副本做校验: 非法/缺失颜色与非正尺寸回退到按 `is_dark`
选择的内置默认调色板(暗→Wusic Dark, 亮→Wusic Light), `schema_version` 为 0 等非法值时归一化,
并写 `warn` 日志。内建主题与外部主题插件都经过同一条 `ThemeSpec` 构建与校验路径。
数据会被复制保存, 因此插件卸载后已应用的样式仍然有效。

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
供需要按主题变化刷新自绘/图标的地方订阅(`ThemeService` 转发为 `sgn_current_theme_changed`)。

Qt 样式插件(`QStylePlugin`) 由 `QStyleFactory` 在启动时发现, 没有公开的运行时卸载/刷新 API;
替换或移除样式插件需要重启。设置界面的 `Rescan Plugins` 只扫描 Wusic 主题插件目录,
不保证更新 Qt 样式插件列表。主题插件数据在应用时复制, 移除插件不会改变当前已应用样式,
刷新列表后该条目消失。

## 7. 图标明暗

图标不在调色板里, 而是准备 light / dark 两套资源, 由"当前主题是否深色"选择。
图标模式可独立于主题配置: `auto` 跟随主题, `light`/`dark` 强制指定
(`ThemeManager::effective_icon_is_dark()` 给出最终结果, `utils::icon::colored_icon_path()`
按结果拼资源路径)。`is_dark` 来自插件调色板; Qt 样式由 `standardPalette()` 窗口底色亮度启发式推断,
因此深色 `QStylePlugin` 在 `auto` 模式下可能仍配浅色图标, 可改用显式图标模式。

新增彩色图标时, light 与 dark 两个资源目录各放一份, 并在资源清单里注册; 否则另一种模式下会缺图。

## 8. 持久化与启动顺序

`ThemeManager` 实现 `IConfigurable`, 保存在 `WusicPlayer.json` 的 `theme` 段:

```json
{
  "theme": {
    "kind": "builtin",
    "id": "wusic.theme.dark",
    "icon_mode": "auto"
  }
}
```

- `kind` 取值: `builtin` / `theme_plugin` / `qt_style`; `id` 为插件 id 或 `QStyleFactory` 样式键。
  不再保存展示名称, 也不保留旧 `source` / `name` 字段的兼容映射。
- **启动时序**: `load_from_json` 只读取选择与图标模式, 不立即应用(此时内建主题/外部插件可能尚未注册);
  组合根(`AppController`) 完成插件扫描、内建主题注册与插件路径恢复后调用
  `ThemeManager::apply_stored_theme()` 统一应用。
- **回退链**: 配置选择不可用(Qt 样式不存在 / 插件缺失 / 配置损坏或旧格式) → 回退内建默认主题
  (`wusic.theme.dark`, 不存在则任选第一个内建主题) 并写日志; 内建主题也不可用 → 保持 Qt 当前样式
  并记录错误。`ThemeManager::resolve_stored_theme()` 可用于预判回退结果。

## 9. 扩展

新增内建主题: 准备一份 `ThemePalette`(可参考 `builtin/wusic_dark_palette.h`), 由组合根包装成
`BuiltinThemePlugin` 注册 —— 不需要改样式代码。

编写主题插件(纯数据): 实现 `IThemePlugin`(IID 保持 `com.wusicplayer.IThemePlugin/1.0`),
只返回 `ThemePalette` 数据, 编译为动态库放入应用旁的 `plugins/` 目录。只需包含公共 `include/`
目录(接口与 `plugin/theme/theme_palette.h`), 不要依赖 `src/`。注意只继承接口链
(`IThemePlugin → IBasicPlugin → QObject`), 不要再直接继承 `QObject`, 否则会产生二义的基类。
模板见 `template/theme_plugin/`。

编写 Qt 样式插件: 按 Qt 标准实现 `QStylePlugin`, 编译为动态库放入 `<app>/styles/`
或 `<app>/plugins/styles/`; 应用侧不修改其绘制, 也不需要 Wusic 主题插件包装。
