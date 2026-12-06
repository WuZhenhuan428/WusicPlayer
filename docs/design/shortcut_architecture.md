# 快捷键 (Command / Shortcut) 架构再设计

> **状态**: 临时参考文件 (步骤 0 已实施; 步骤 1 起按"组件自注册"需求修订) · **最后更新**: 2026-12-06
>
> **修订**: 2026-12-06 初稿 · 2026-12-06 修订 (新增"组件自注册"需求: 命令与触发面分离)
>
> **目的**: 记录现状结构、已确认缺陷与目标结构, 作为后续重构时的对照基准。
> 重构完成后本文件应合并进 [`../ARCHITECTURE.md`](../ARCHITECTURE.md) 或移入 `docs/history/`。
>
> **涉及模块**: `model/shortcuts_view_model` · `controller/shortcuts_controller` ·
> `view/settings_panel/{settings_panel,shortcuts_panel}` · `view/dialogs/keyboard_input_read_dialog` ·
> `panel_coordinator` · `view/main_window` (菜单) · `app_controller` (组合根)

## 1. 现状

### 1.1 文件与职责

| 文件                                                        | 现在的职责                                                                    |
| ----------------------------------------------------------- | ----------------------------------------------------------------------------- |
| `model/shortcuts_view_model/shortcuts_types.hpp`            | `ShortcutScope` / `ShortcutActionId` 枚举, `Descriptor` / `Binding` / `Item`  |
| `model/shortcuts_view_model/shortcuts_view_model.{hpp,cpp}` | 表格模型 + **冲突计算** + `setData` 改绑                                      |
| `controller/shortcuts_controller.{h,cpp}`                   | 注册表 + 绑定表 + `QShortcut` 安装 + 配置读写 + 模型重建 (6 张 `QHash`)       |
| `view/settings_panel/shortcuts_panel/*`                     | 表格视图, 双击打开捕获对话框, 另存一份面板自身配置                            |
| `view/dialogs/keyboard_input_read_dialog.*`                 | 按键捕获 (`Esc` 取消 / `Enter` 应用)                                          |
| `panel_coordinator.cpp`                                     | 8 条默认动作的"声明 + 实现"、scope host 解析、面板接线、Apply/Restore/Default |

### 1.2 运行期链路

```
注册期  PanelCoordinator::ensure_shortcuts_controller
          -> new ShortcutsController
          -> register_default_shortcuts()        // 8 x register_operation
               -> register_action: 写 desc/handle/owner/binding 四张表
               -> rebind()                        // 销毁并重建 QShortcut
               -> rebuild_view_model()            // QHash 遍历 -> set_items -> beginResetModel
          => 8 条动作 = 8 次整表重置 + 8 次快捷键重建

加载期  ConfigManager::load_all
          -> ShortcutsController::load_from_json
          -> apply_bindings(): 每条 binding 调 set_shortcut + enable_action
          => 16 次 rebind + 16 次整表重置

编辑期  (A) 双击单元格 -> KeyboardInputReadDialog -> sgn_rebind_requested(ActionId, seq)
        (B) 内联编辑 (默认委托) -> ShortcutsViewModel::setData -> update_binding()
             -> sgn_binding_changed -> ShortcutsController::on_binding_changed
             -> set_shortcut -> rebind + rebuild_view_model (在 setData 栈内 reset model)

应用期  Apply   -> ConfigManager::save_all()
        Restore -> 重读 json -> load_from_json
        Default -> reset_all_to_default()      // 每条再走 2 次 rebind
```

### 1.3 已确认的缺陷

| #   | 缺陷                                                                                                                                                  | 证据 / 位置                                                                                                                                             |
| --- | ----------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 1   | **行号被当成枚举值**, 改某行会改到别的动作                                                                                                            | 旧代码 `set_shortcut(static_cast<ShortcutActionId>(idx.row()), ks)`; 行序来自 `QHash` 遍历, 两次运行不同 (row0=OpenSearch / row0=ShowHideDesktopLyrics) |
| 2   | 行序每次启动都变 (QHash 迭代序 + 随机 seed), 面板内容不稳定                                                                                           | 同上; `ShortcutsController::rebuild_view_model`                                                                                                         |
| 3   | **两条编辑路径并存**: `flags()` 给了 `ColKeySequence` `ItemIsEditable` (默认委托内联编辑) + 双击开对话框                                              | `shortcuts_view_model.cpp` `flags()`; `shortcuts_panel.cpp` `doubleClicked`                                                                             |
| 4   | `rebind()` 先 `deleteLater()` 再新建, 同一键短时间内存在多个 `QShortcut` (激活时报 Ambiguous)                                                         | `shortcuts_controller.cpp` `rebind()`; `apply_bindings` 每条触发 2 次                                                                                   |
| 5   | **在 `setData` 栈内 `beginResetModel`**, 委托正在编辑的索引被销毁; `dataChanged` 连发两次                                                             | `update_binding` + `recompute_conflicts`                                                                                                                |
| 6   | 菜单与快捷键是两套实现: 菜单 `Open` -> `MainWindow::on_open_file` (3 种扩展名, 播单文件); `Ctrl+O` -> `PlaylistController::import_files()` (多选导入) | `main_window.cpp` `build_menu_bar` vs `panel_coordinator.cpp` `register_default_shortcuts`                                                              |
| 7   | `ShortcutScope` 名不副实: `DesktopLyrics` 的 host 被设为 `main_window`; 解析失败时静默 `return`                                                       | `panel_coordinator.cpp` `set_scope_host`; `resolve_scope_host`                                                                                          |
| 8   | 冲突只显示不拦截; 配置双写 (`shortcuts.bindings` 与 `shortcuts_panel.geometry`); `Ctrl+Tab` 类快捷键绕过体系                                          | `shortcuts_controller.cpp` / `shortcuts_panel.cpp` / `app_controller.cpp` (`QShortcut(Tab)`)                                                            |
| 9   | 无任何单元测试                                                                                                                                        | `test/` 下无 shortcut 用例                                                                                                                              |

### 1.4 同一个"行为"存在多份实现 (自注册需求的直接动因)

| 行为              | 实现 1                                                                | 实现 2                                                          | 实现 3                                                                       |
| ----------------- | --------------------------------------------------------------------- | --------------------------------------------------------------- | ---------------------------------------------------------------------------- |
| 播放/暂停         | `ControlBar` 按钮 → `sgn_btn_play_pause_clicked` → `playback_service` | 快捷键 `PlayPause` → `playback_ctl->play()/pause()`             | 托盘 `QAction` (`app_controller.cpp` `initialize_sys_tray`) 自带图标切换逻辑 |
| 显示/隐藏桌面歌词 | 菜单 `act_show_desktop_lyrics_` → `setVisible(checked)`               | 侧栏按钮 → `sgn_toggle_desktop_lyrics` → `setVisible(!visible)` | 快捷键 `ShowHideDesktopLyrics` → 额外 `setParent(nullptr)` 再 show/hide      |
| 停止              | 侧栏/工具栏按钮                                                       | 快捷键 `Stop`                                                   | 托盘 `QAction stop`                                                          |

结论: 现在"行为"散落在 **控制器 / 快捷键 / 菜单 / 托盘 / 侧栏** 五处, 每加一个入口就复制一次语义。
把"命令"抽成单一实体、由组件自己声明, 是把这些复制点收拢的唯一办法。

## 2. 新增需求: 组件自注册

### 2.1 需求陈述

> 希望每个组件能自行注册自己的行为(类似于"在配置文件里添加一个选项"): 新增一个可触发行为时,
> 只在实现该行为的组件内加一处声明, 不需要去中心化的函数/清单里补一行。

等价的三条验收标准:

1. 给 `LibraryBrowserWidget` 加一个"刷新媒体库"快捷键, **只改 library_browser 相关文件**;
2. 新增动作的行序在快捷键面板中**稳定且可预期**(不因注册顺序/容器迭代序改变);
3. 同一个行为在菜单、托盘、按钮、快捷键中**只有一份实现**, 其余都是"呈现面"。

### 2.2 评估结论: 可行, 但必须区分"命令"与"呈现面"

需求本质上是 **Command 模式 + 声明式注册**。它成立的前提是把当前混在一起的三件事拆开:

| 概念                      | 是什么                                                   | 归属                                      | 生命周期                 |
| ------------------------- | -------------------------------------------------------- | ----------------------------------------- | ------------------------ |
| **命令 (Command)**        | "可以做什么": 稳定 id + 默认键 + 分组 + 作用域 + handler | 实现该行为的模块(controller/service/组件) | 应用级, **不随界面销毁** |
| **呈现面 (Presentation)** | "在哪触发": 菜单项、托盘项、按钮、快捷键                 | 承载界面的模块                            | 随界面生灭               |
| **绑定 (Binding)**        | 用户自定义的键位                                         | `BindingStore`(持久化)                    | 应用级                   |

如果让"组件在构造函数里往全局表里塞命令", 会同时踩三个坑:
瞬态面板(搜索面板/EQ/日志窗口都是 `WA_DeleteOnClose`)会重复注册、销毁后命令消失;
注册顺序等于行序(就是我们刚修掉的 bug 类别); 组件销毁后 handler 悬空。

因此自注册的正确形态是: **组件声明"我有哪些命令" + "如何绑定 handler", 由组合根统一调用一次**;
且 handler 必须能容忍"目标控件暂时不存在"(惰性解析)。

### 2.3 动作分三类, 只有前两类进注册表

| 类型                | 判据                                 | 例子                                                      | 注册方式                                       |
| ------------------- | ------------------------------------ | --------------------------------------------------------- | ---------------------------------------------- |
| **Global**          | 应用级, 与应用同寿                   | 播放/暂停、停止、打开设置、退出                           | 由功能层(controller/service)声明               |
| **Component-local** | 某个常驻组件自身的交互               | 刷新媒体库、显示/隐藏桌面歌词、定位当前播放、搜索面板开关 | 由该组件声明, handler 用 `QPointer` 惰性访问   |
| **Ephemeral**       | 只在某窗口可见时有效, 且不用户自定义 | 对话框内的 `Esc`/`Enter`、搜索框内导航                    | **不进注册表**, 继续用该窗口自己的 `QShortcut` |

把 Ephemeral 排除在外是刻意的: 它们不属于"用户可配置的选项", 进注册表只会让面板出现一堆
"作用域未知"的行, 并制造生命周期问题。

## 3. 目标结构 (v2)

```
core/command/                CommandId(字符串键) / CommandSpec / ICommandContributor / CommandScope  ← 无 QtWidgets 依赖
service/command/             CommandRegistry(收集+校验+排序) / BindingStore(持久化+冲突) / Presenter(QAction/QShortcut)
model/…/shortcuts_model      只读快照 + 分组/搜索(proxy)
view/…/shortcuts_panel       只读表格 + draft/commit
各组件 (view; controller)    实现 ICommandContributor: 声明自己的命令并绑定 handler
组合根 (AppController)       for (auto* c : main_window->command_contributors()) c->contribute(registry);
```

### 3.1 关键类型 (已落地于 `src/core/command/`)

```cpp
// core/command/command_spec.h
enum class CommandGroup { Playback = 0, Playlist, Library, Lyrics, Window, Help, Count };
enum class CommandScope { Application, Component };   // Component = 宿主控件内

struct CommandSpec {
    QString      id;                        // "library.refresh" —— 稳定、可读、写进配置
    CommandGroup group = CommandGroup::Playback;
    int          order = 0;                 // 组内顺序, 建议 10/20/30 留空隙
    QKeySequence default_key;
    CommandScope scope = CommandScope::Application;
    bool         editable = true;           // 是否允许用户改键
    bool         checkable = false;         // 菜单/托盘需要勾选态
    bool         in_menu = false;           // 是否需要注册表托管 QAction
    QString      icon;                      // 可选: 菜单/托盘图标
};

// core/command/command_registry.h —— 抽象接口, 实现位于 service 层
class CommandRegistry {
public:
    using Handler = std::function<void()>;
    virtual void bind_handler(const QString& id, Handler handler) = 0;
};

// core/command/command_contributor.h
class ICommandContributor {
public:
    [[nodiscard]] virtual QVector<CommandSpec> command_specs() const = 0;
    virtual void bind_commands(CommandRegistry& registry) = 0;   // 只 bind handler
};

// core/command/command_sort.h —— 纯函数
[[nodiscard]] bool display_less(const CommandSpec&, const CommandSpec&);
[[nodiscard]] QVector<CommandSpec> sorted_for_display(QVector<CommandSpec> specs);
[[nodiscard]] QVector<QString> duplicate_ids(const QVector<CommandSpec>& specs);
```

### 3.2 组件的写法 (以 LibraryBrowser 为例)

```cpp
// view/library_browser/library_browser_commands.cpp —— 与组件同目录, 新增命令只改这里
namespace {
constexpr std::string_view kRefresh = "library.refresh";
constexpr std::string_view kOpenSettings = "library.open_settings";
}

QVector<CommandSpec> LibraryBrowserWidget::command_specs() const
{
    return {
        {kRefresh, CommandGroup::Library, 10, QKeySequence(Qt::Key_F5), CommandScope::Component, true, false, false, "refresh"},
        {kOpenSettings, CommandGroup::Library, 20, QKeySequence(), CommandScope::Component, true, false, false, nullptr},
    };
}

void LibraryBrowserWidget::bind_commands(CommandRegistry& registry)
{
    QPointer<LibraryBrowserWidget> self(this);
    registry.bind(kRefresh, [self]() { if (self) { emit self->sdn_refresh_library_requested(); } });
    registry.bind(kOpenSettings, [self]() { if (self) { emit self->sgn_open_library_settings_requested(); } });
}
```

要点: 组件只声明"我可被触发什么", **不做**持久化、不建 `QShortcut`、不碰面板;
`QPointer` + 判空使"控件已销毁"退化为空操作, 命令本身仍在(呈现为禁用), 不会从面板消失。

### 3.3 组合根: 一行完成注册

```cpp
// AppController
QVector<ICommandContributor*> contributors;
contributors << playback_controller_                 // Global: 播放/暂停/停止/上下曲/静音
             << playlist_controller_                 // Global: 打开/保存列表、定位当前播放
             << main_window_->command_contributors();// 组件: control_bar / side_panel / library_browser / song_table ...
for (auto* c : contributors) { c->contribute(*command_registry_); }
command_registry_->seal();   // 之后禁止再注册, 触发重复检测与排序固化
```

`MainWindow::command_contributors()` 只是一次性返回它的子组件列表(与"构造了哪些子控件"同步),
新增组件时在**它自己的构建函数里登记**, 仍然不产生"跨文件清单维护"的负担。

### 3.4 排序: 三段式, 保证确定性

```cpp
sort by ( int(group), order, id )     // id 作为最终兜底: 两个组件误用相同 order 也不会抖
```

- `group` 用**枚举**, 顺序在代码里固定(等于"配置文件里的段落顺序");
- `order` 由组件自选, 只表达"组内先后";
- `id` 兜底 ⇒ 与注册顺序、`QHash` 迭代序、文件编译顺序**全部无关**。
  这条排序是纯函数 → 单测直接断言"打乱注册顺序结果不变"(对应缺陷 #1/#2)。

### 3.5 校验: 在 `seal()` 时一次性拒绝

- 重复 `id` → 启动时 `assert`/日志 + 测试拦截(不允许静默覆盖);
- `Component` 作用域但组件没提供宿主控件 → 警告并降级为 `Application`;
- `editable == false` 却给了空键 → 警告(不可编辑又无默认键 = 永远无法触发);
- 组内 `order` 冲突 → 只记 warning(允许, 由 id 兜底排序)。

### 3.6 呈现面统一 (消除 §1.4 的重复实现)

一旦命令是单一实体, 四个呈现面都只是"绑定":

| 呈现面     | 现在                                                           | 目标                                                                                                               |
| ---------- | -------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------ |
| 菜单       | `MainWindow` 里 13 个 `QAction` + 各自 connect                 | 由 `CommandSpec::in_menu` + `menu_path` 决定, `MainWindow` 只负责把 `registry.action(id)` 插入菜单(或完全数据驱动) |
| 托盘       | `AppController` 里 7 个 `QAction` + 自己的 play/pause 图标逻辑 | 复用同一批 `QAction`; 图标/勾选态由命令的 `icon`/`checkable` + 状态同步解决                                        |
| 工具栏按钮 | 各自 `connect` 到 controller                                   | 保持(按钮是 UI 细节), 但改为 `action->trigger()` 而非复制语义                                                      |
| 快捷键     | `QShortcut` 常驻, `setKey()` 改绑                              | 同左, 由 `BindingStore` 驱动                                                                                       |

状态同步(如"播放中时显示暂停图标")从"每个呈现面各写一遍"变为**命令状态单一来源**:
`CommandRegistry` 暴露 `bool is_checked(id)` / `Signal state_changed(id)`, 呈现面按需订阅。

## 4. 命令 ID 方案

| 方案                       | 优点                                 | 缺点                                                          | 结论     |
| -------------------------- | ------------------------------------ | ------------------------------------------------------------- | -------- |
| 共享 `enum class ActionId` | 编译期检查、可 `switch`              | 每个新命令都要改**同一个**头文件 → 与"组件自注册"相悖, 易冲突 | ✗        |
| 纯字符串(散落硬编码)       | 零中心化                             | 拼写错误只在运行时暴露                                        | △        |
| **字符串 + 每模块常量**    | 模块内拼写错误是编译错误; 无共享枚举 | 跨模块引用某常量需 include 其头                               | **推荐** |

- id 形如 `"<域>.<动作>"`: `playback.play_pause`、`library.refresh`、`lyrics.toggle_window`。
- 配置里直接存 id, **与行序、枚举值、代码顺序全部解耦**(现在的 enum 数字一旦重排就会串味)。
- **不做配置版本与兼容层**: 目前无其他使用者, 旧的 `bindings[].action_id` 直接按新 id 重命名即可,
  不为一次性迁移引入 `version` 字段与别名表(保持代码干净)。

## 5. 与现状的对照

| 现状                                                       | 目标                                                          |
| ---------------------------------------------------------- | ------------------------------------------------------------- |
| `ShortcutActionId` + `Descriptor`(QHash 存储)              | `CommandSpec`(字符串 id + group/order, 有序)                  |
| `PanelCoordinator::register_default_shortcuts`(8 行硬编码) | 各组件 `command_specs()` + `bind_commands()`, 组合根遍历      |
| `ShortcutsController::binding_map_`                        | `BindingStore`(IConfigurable, 带 version)                     |
| `ShortcutsController::set_shortcut/rebind`                 | `BindingStore::set_key` + `Presenter`(常驻 QShortcut/QAction) |
| `ShortcutsViewModel::recompute_conflicts`                  | `BindingStore::conflicts()`(纯函数)                           |
| `ShortcutsViewModel::setData/update_binding`               | 删除; 由 `rebind_requested` 驱动 draft                        |
| `MainWindow` 13 个手工 `QAction`                           | 命令声明决定菜单项; `MainWindow` 只做组装                     |
| 托盘 7 个 `QAction` + 私有 play/pause 逻辑                 | 复用命令的 `QAction`                                          |
| `AppController` 里的 `Tab` 硬编码 `QShortcut`              | `playlist.locate_current`(Component 作用域)                   |
| `ShortcutScope` 5 种(且 `DesktopLyrics` 映射错误)          | `CommandScope{Application, Component}`, 宿主由组件提供        |

## 6. 迁移步骤 (修订)

| 步骤 | 内容                                                                                                                                                                                                                                                      | 状态     |
| ---- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------- |
| 0    | 修掉映射错误: `RoleActionId` 取代 `idx.row()`; 信号携带 id; 关闭内联编辑; `rebind` 复用 `QShortcut`; 设置面板"选中即切页"                                                                                                                                 | ✅ 已完成 |
| 1    | `core/command`: `CommandSpec` / `ICommandContributor` / `CommandRegistry`(抽象) / 排序与重复检测纯函数 + 单测                                                                                                                                             | ✅ 已完成 |
| 2    | `service/command`: `CommandService`(`CommandRegistry` 实现 + 收集/校验/`seal`) + `BindingStore`(持久化) + 冲突纯函数; `ShortcutsController` 变薄适配层; 模型改只读快照                                                                                    | ✅ 已完成 |
| 3    | **迁移 8 条现有命令到"组件自注册"**: `PlaybackController` / `PlaylistController` / `MainWindow` / `PanelCoordinator` 各自实现 `ICommandContributor`; 删除 `register_default_shortcuts`; 命令 id 改为 `域.动作`; 删除 `ShortcutActionId` / `ShortcutScope` | ✅ 已完成 |
| 4    | 面板交互: 分组列(取代作用域列) + 搜索过滤(proxy) + 草稿/Apply 提交 + 行集合不变时的定点 `dataChanged`                                                                                                                                                     | ✅ 已完成 |
| 5    | 呈现面统一: 菜单/托盘改用 `registry.action(id)`; 移除 `on_open_file` 与 `import_files` 的分叉                                                                                                                                                             | 待做     |
| 6    | 补齐剩余命令(控制栏、播放列表树、搜索面板…); `ShortcutScope` 已在步骤 3 删除                                                                                                                                                                              | 待做     |
| 7    | 文档与测试补全 (配置不做版本/兼容层, 见 §4; 数据驱动菜单见 §9)                                                                                                                                                                                            | 待做     |

步骤 3 是本次新需求的核心; 它刻意放在 1/2 之后, 保证每一步结束时应用行为不变(旧适配层仍在)。

### 步骤 4 的实际改动 (已完成)

- **草稿/提交**: 双击改键只写 `ShortcutsController` 的草稿(`set_draft_key`), 服务里的绑定不变;
  面板显示草稿值并实时算冲突。`Apply` → `apply_draft()`(批量 `set_keys`, 只发一次 reload);
  `Restore` → 丢弃草稿并从配置重读; `Default` → 把草稿填成默认值(**同样需要 Apply**)。
  三者语义因此一致: 都只改草稿, 只有 Apply 落到运行中的绑定。
- **冲突拦截**: 草稿存在冲突时 `Apply` 置灰(此前冲突只显示、不阻止提交)。
- **分组列**: `ColScope` 换成 `ColGroup` —— 分组才是用户导航依据, 作用域(Global/Window)是实现细节。
- **搜索**: `le_search_` 接上 `QSortFilterProxyModel`(匹配名称/命令 id/分组/键位), 该控件此前未接线。
- **定点刷新**: `ShortcutsViewModel::set_items` 在行集合(数量与 id 顺序)不变时逐行比较,
  只对变化的行发 `dataChanged`; 行集合变化才 `beginResetModel`。避免改一个键就丢失选中行与滚动位置。
- **批量提交**: `CommandService::set_keys()` 一次写多个键位后只发一次 `sgn_bindings_reloaded`,
  否则 N 条改动会触发 N 次全量重装。

测试: `test/model/shortcuts_view_model.cpp`(首次写入 reset / 只改一行只发一次 dataChanged /
行数变化才 reset / 模型只读); `test/service/command_service.cpp` 增加批量改键只发一次信号。

验证: 全量 `ctest` **31/31**; 行为探针确认"草稿不改服务 → Apply 才生效 → 冲突检测 → 丢弃回滚";

### 步骤 3 的实际改动 (已完成)

命令迁到各自的组件, **新增命令只需改组件自己**:

| 组件 | 命令 id | 分组/序号 | 默认键 |
| --- | --- | --- | --- |
| `PlaybackController` | `playback.play_pause` | Playback/10 | Space |
| | `playback.stop` | Playback/20 | S |
| `PlaylistController` | `playlist.save` | Playlist/10 | Ctrl+S |
| | `playlist.open_files` | Playlist/20 | Ctrl+O |
| | `playlist.load` | Playlist/30 | Ctrl+Shift+O |
| `MainWindow` | `lyrics.toggle_window` | Lyrics/10 | Ctrl+L |
| | `lyrics.toggle_lock` | Lyrics/20 | (不可编辑, 无键) |
| `PanelCoordinator` | `panel.open_settings` | Window/10 | Ctrl+, |
| | `panel.open_search` | Window/20 | Ctrl+F |

关键变化:

- **`ICommandContributor` 增加 `command_host()`**: Component 作用域命令的快捷键挂到组件自己的控件;
  全局命令挂到 `CommandService::default_host()`(组合根注入的主窗口), 保持与迁移前一致的
  `ApplicationShortcut` 语义。
- **`ShortcutsController` 变成纯呈现层**: 构造函数接收 `CommandService*`, 只保留
  `reload()` / `set_key()` / `reset_all_to_default()` / `view_model()`; 不再有注册接口。
- **组合根新增 `AppController::initialize_commands()`**: 在 `initialize_config()` **之前**收集
  4 个 contributor → `seal()` → 注入默认宿主 → `reload()`。顺序很关键: 配置加载需要命令表已存在,
  否则 `BindingStore` 会把未知 id 当成"已移除命令"丢弃。
- **删除旧枚举**: `ShortcutActionId` / `ShortcutScope` / `ShortcutDescriptor` / `ShortcutBinding`
  全部移除; `ShortcutsViewModel` 改吃 `wusic::shortcuts::CommandItem`(spec + 键位 + 冲突),
  `RoleActionId` 改名 `RoleCommandId` 并直接携带字符串 id。
- **顺带消除重复实现**: 桌面歌词的"显示/隐藏"原本在菜单、侧栏、快捷键各写一份, 现在统一为
  `MainWindow::toggle_desktop_lyrics()`; `toggle_desktop_lyrics_lock()` 同理。

验证:

- 全量 `ctest` **30/30** 通过
- 应用启动日志: `[COMMAND] sealed with 9 commands` / `9 commands registered`, 无 `no handler bound`
- 行为探针(临时程序): 全局命令装 2 个 `QShortcut` 到主窗口、组件命令装 1 个到子控件;
  改键复用同一对象(数量不变)、禁用后不再可触发、同键冲突双方被标记; 模型行序与 id 正确
- `clang-format` / `clang-tidy-22` 对改动文件无新增告警(仅既有 `misc-const-correctness`)

### 步骤 2 的实际改动 (已完成)

新增 `src/service/command/`:

| 文件                        | 内容                                                                                                                   |
| --------------------------- | ---------------------------------------------------------------------------------------------------------------------- |
| `binding_store.{h,cpp}`     | 默认值(来自 `CommandSpec`)+ 覆盖值(配置); `IConfigurable`, sub_key `shortcuts`, JSON 格式与迁移前一致                  |
| `command_conflicts.{h,cpp}` | `find_conflicts(KeyEntry)` 纯函数: 同域同键才冲突, **双方都标记**, 空键/禁用不参与                                     |
| `command_service.{h,cpp}`   | `CommandRegistry` 实现: `add_contributor` / `bind_handler` / `seal()` / `invoke` / 键位读写; 持久化委托 `BindingStore` |

配套改动:

- `ShortcutsController` 变为薄适配层: 只做"枚举 → 命令声明"翻译、`QShortcut` 常驻安装、模型快照组装;
  **不再是 `IConfigurable`**, 持久化统一由 `CommandService` 承担(组合根改为注册 service)。
- `ShortcutsViewModel` 变为**只读快照**: 删除 `setData` / `update_binding` / `recompute_conflicts` /
  `sgn_binding_changed` / `sgn_conflict_updated`, 冲突由 controller 用 `find_conflicts` 预计算后写入。
- `ShortcutsController::seal()` 由 `PanelCoordinator::register_default_shortcuts()` 末尾调用。

测试: `test/service/{binding_store,command_conflicts,command_service}.cpp`
(默认值/覆盖/重置/配置往返/已移除命令被丢弃; 冲突域/双方标记/禁用与空键; 收集分发/`seal` 拒绝后注册/键位信号/配置委托)。

验证:

- 全量 `ctest` **30/30** 通过(新增 3 个测试可执行文件)
- 启动日志确认 `[COMMAND] sealed with 8 commands`, 无 "no handler bound" 警告
- 行为探针(临时程序, 不进入仓库)确认: 注册 2 条命令后宿主有 2 个 `QShortcut`; `invoke` 经
  `CommandService` 分发; 加载配置后禁用项被移除(计数 2→1)、自定义键生效; 同键触发冲突标记
- `clang-format` 干净; `clang-tidy-22` 对新增/改动文件无告警

### 步骤 1 的实际改动 (已完成)

新增 `src/core/command/` (均无 QtWidgets 依赖, 只用到 `Qt6::Gui` 的 `QKeySequence`):

| 文件                    | 内容                                                                             |
| ----------------------- | -------------------------------------------------------------------------------- |
| `command_spec.h`        | `CommandGroup`(固定段序) / `CommandScope` / `CommandSpec`                        |
| `command_registry.h`    | 抽象接口 `CommandRegistry::bind_handler(id, handler)` —— core 不反向依赖 service |
| `command_contributor.h` | `ICommandContributor`(`command_specs()` + `bind_commands()`)                     |
| `command_sort.{h,cpp}`  | `display_less`(group, order, id) / `sorted_for_display` / `duplicate_ids`        |

测试 `test/core/command_sort.cpp`(4 用例): 注册顺序打乱后结果不变、入参不被修改、
组内同 order 由 id 兜底、跨组互不干扰、重复 id 按首次出现顺序只报一次。

验证: `ctest -R command_sort` 19 断言通过; 全量 `ctest` 27/27; `clang-format` / `clang-tidy-22` 干净。

### 步骤 0 的实际改动 (已完成)

- `panel_coordinator.cpp`: `sgn_keybiding_changed(QModelIndex, ...)` ->
  `sgn_rebind_requested(ShortcutActionId, ...)`, 协调器不再做 row -> enum 转换。
- `shortcuts_panel.cpp`: 双击时先用 `RoleActionId` 解析出 `ActionId`, 再发信号;
  列不是 `ColKeySequence` 时直接返回。
- `shortcuts_view_model.cpp`: `flags()` 只返回 `Selectable | Enabled`, 取消内联编辑,
  使"捕获对话框"成为唯一改绑入口 (`setData` 暂保留以便后续步骤迁移)。
- `shortcuts_controller.cpp`: `rebind()` 复用已有的 `QShortcut` 对象 (先 `setEnabled(false)`,
  需要时 `setKey`/`setContext`, 最后启用; 宿主变化才丢弃旧对象),
  消除"同一键存在多个 QShortcut"的窗口。
- `settings_panel.cpp`: 连接 `currentRowChanged`, 单击/键盘选择即可切到对应页。

> 注意: 步骤 0 之后 `ActionSpec::editable` 在"双击对话框"这条路径上尚未生效
> (现有 8 条动作都是可编辑的, 暂无影响); 步骤 1 引入 `ActionSpec` 时补上校验。

验证 (链接项目静态库的临时探针, 不进入仓库):

```
after register: shortcuts on host = 4
after load:     shortcuts on host = 4   (旧实现为 12: 每条 binding 触发两次 deleteLater 重建)
row 3 -> Stop 改绑 Ctrl+J -> Ctrl+J 落在 row 3 (Stop)
```

`ctest` 26/26 通过; 应用在 xvfb 下启动无 error/崩溃。

## 7. 测试计划 (修订)

| 用例集                              | 覆盖点                                                                                              |
| ----------------------------------- | --------------------------------------------------------------------------------------------------- |
| `test/core/command_sort.cpp`        | 打乱注册顺序 → 排序结果不变; group 序; order 冲突时 id 兜底                                         |
| `test/service/command_registry.cpp` | 重复 id 被拒; `seal()` 后拒绝注册; `Component` 无宿主降级; handler 分发                             |
| `test/service/binding_store.cpp`    | `set_key`/`reset_to_defaults`; 持久化 round-trip; v0→v1 迁移                                        |
| `test/service/conflicts.cpp`        | 同 group 同键冲突; 不同 scope 不冲突; 空键/禁用不参与                                               |
| `test/model/shortcuts_model.cpp`    | 分组行序稳定; 定点 `dataChanged`; draft → commit 不改原快照                                         |
| `test/view/contributors.cpp`        | 每个 contributor 的 `command_specs()` 无重复 id、id 符合 `<域>.<动作>`、`editable=false` 必带默认键 |

最后一条是"自注册"特有的防线: 分散注册最大的风险就是**重复与命名漂移**, 用测试把纪律固化。

## 8. 风险与待决策

### 8.1 风险

- **分散注册 = 发现性下降**: 命令不再集中在一处, 排查"这个键被谁占用"需要工具。
  对策: 加一个调试用命令表导出(或 `/verify` 里打印), 以及 `seal()` 时的启动日志。
- **组件持有命令但不该拥有语义**: 例如"刷新媒体库"其实要经过 `LibraryManager`;
  组件只应 `emit` 自己的意图信号, 真实逻辑仍在 service。若组件直接操作 model, 会破坏分层。
- **`service` 已经反向依赖 `view`**: `library_interaction_service.cpp` / `tag_writeback_service.cpp`
  直接 include `view/main_window.h`。本次引入的 `ICommandContributor` 放在 `core/`,
  **不得**让 `core/command` 反向依赖 view/service, 否则会把这个既存问题放大。
- **瞬态面板**: 沿用"不进注册表"的约定; 若将来确需可配置, 再引入 `Component` 作用域的
  动态注册(带 detach 语义), 不要提前设计。
- **翻译时机**: `tr()` 在注册期求值, 语言切换需重启(现状已如此), 需在文档中说明。

### 8.2 已确认的决策 (2026-12-06)

1. **菜单保持手工组装**: `MainWindow` 继续自己构建菜单结构与分隔符, 只是动作对象(`QAction`)
   从注册表按 id 取, 不再自己 `new QAction` 并各自 connect。数据驱动的 `menu_path` 记入 §9 长期待办。
2. **id 使用字符串**: 形如 `<域>.<动作>`, 每个模块用局部常量定义, 不引入共享枚举。
3. **Ephemeral 不纳入注册表**: 对话框/输入框内的临时按键继续用该窗口自己的 `QShortcut`。
4. **不做配置版本与兼容层**: 没有既有用户, 直接改键名, 不引入 `version`/别名表。

## 9. 长期待办 (不在本次范围)

- **数据驱动菜单**: 由 `CommandSpec::menu_path` + `order` + 分隔符标记自动装配菜单。
  当前的障碍是勾选态同步、动态子菜单(排序规则)与分隔符表达, 需要先有一套"菜单节点"模型;
  在命令总数还少(约 20)时收益不抵复杂度, 故推迟。
- **命令表导出**: 调试面板或 CLI 打印"id / 分组 / 当前键 / 作用域", 缓解分散注册带来的发现性问题。
