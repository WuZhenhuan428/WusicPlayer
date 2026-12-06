# 快捷键 (Command / Shortcut) 架构再设计

> **状态**: 临时参考文件 (步骤 0 已实施, 步骤 1–6 待定) · **最后更新**: 2026-12-06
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

## 2. 目标结构

### 2.1 分层

```
core/command/            ActionId / ActionSpec (声明式元数据) / CommandHandler      ← 无 UI 依赖
service/command_service  CommandRegistry + BindingStore + 冲突规则 + 持久化 (IConfigurable)
                         + 动作到 Qt 的落地 (QAction / QShortcut)
model/…/shortcuts_model  只读快照模型 (Role 暴露 ActionId / 冲突 / enabled)
view/…/shortcuts_panel   只读表格 + draft 编辑, 只发 rebind_requested(ActionId, QKeySequence)
组合根 (AppController)   CommandCatalog: 一张表声明所有动作 + handler, 只在这里出现业务依赖
```

与现状相比被**删除**的东西: `controller/shortcuts_controller`(职责拆到 registry/store)、
模型里的冲突计算与 `setData`、`PanelCoordinator` 里的快捷键注册。

### 2.2 关键类型 (示意)

```cpp
// core/command/action_spec.hpp
enum class ActionId { PlayPause, Stop, OpenSearch, /* ... */ };

struct ActionSpec {
    ActionId       id;
    QString        group;        // 设置面板分组 (Playback / Window / Playlist ...)
    int            order;        // 组内显式顺序 —— 行序稳定, 不依赖容器迭代序
    QKeySequence   default_key;
    ShortcutScope  scope;
    bool           editable = true;
    bool           in_menu  = false;  // 需要暴露为菜单项 (统一 QAction)
};

// service/command/command_registry.hpp
class CommandRegistry {                      // 单一事实来源
public:
    void register_command(ActionSpec spec, CommandHandler handler);
    [[nodiscard]] const QVector<ActionSpec>& specs() const;   // 已按 group/order 排好序
    void invoke(ActionId id);
};

// service/command/binding_store.hpp  (IConfigurable, sub_key = "shortcuts")
class BindingStore {
public:
    [[nodiscard]] BindingSnapshot snapshot() const;           // id -> key/enabled (已规范化)
    bool set_key(ActionId id, const QKeySequence& key);       // 立即生效, 返回是否与冲突策略相容
    void reset_to_defaults();
    [[nodiscard]] QVector<Conflict> conflicts(const BindingSnapshot&) const;  // 纯函数
};
```

### 2.3 关键约束 (从缺陷直接反推)

1. **身份只走 `ActionId`**。模型只存 `ActionId`; 任何 UI -> 逻辑的转换都从
   `index.data(RoleActionId)` 取, 禁止 row -> enum。行序由 `ActionSpec::order` 决定。
2. **唯一编辑入口**。`flags()` 不再返回 `ItemIsEditable`; 改绑只有
   "双击 -> 捕获对话框 -> `rebind_requested(ActionId, seq)`" 一条路径。
3. **draft / commit**。面板持有 draft 副本 (由 `BindingSnapshot` 拷贝而来),
   `Apply` 才提交给 `BindingStore`; 关闭/取消丢弃。冲突在 draft 阶段判定, 有冲突时禁用 Apply。
   这样 `Restore`(回到磁盘状态) / `Default`(回到 default_key) 都是"改 draft", 语义自然。
4. **模型只读**。更新用定点 `dataChanged` (按 `ActionId` 找行), 不使用 `set_items` 全表重置,
   避免丢失选中行与滚动位置。
5. **`QShortcut` 只创建一次**。每个动作持有一个常驻对象, 改绑只 `setKey()`(必要时先
   `setEnabled(false)`), 不 delete/create。
6. **菜单与快捷键同源**。`in_menu` 的动作由 service 创建 `QAction`(text/shortcut/enabled 都在
   一处维护), `MainWindow` 只负责把 action 放进菜单; 非菜单动作 (`in_menu = false`) 走 `QShortcut`。
   这样"菜单点了什么"与"按键触发什么"永远一致, 菜单项也能显示自定义后的按键。
7. **scope 语义收敛**。只保留两种: `Application`(全局) 与 `Window(host)`(宿主窗口内)。
   宿主显式注入 (`register_host`), 解析失败打 warning 并在 `showEvent` 重试, 绝不静默丢绑定。
8. **配置单一化**。`shortcuts: { version, bindings }`; 面板几何并入 `settings_panel.pages.*`。

## 3. 与现状的对照

| 现状                                                   | 目标                                                           |
| ------------------------------------------------------ | -------------------------------------------------------------- |
| `ShortcutActionId` + `Descriptor` (QHash 存储)         | `ActionId` + `ActionSpec` (有序声明表)                         |
| `ShortcutsController::register_operation(...)`         | `CommandRegistry::register_command(spec, handler)`             |
| `ShortcutsController::binding_map_`                    | `BindingStore` (IConfigurable, 带 version)                     |
| `ShortcutsController::set_shortcut/rebind`             | `BindingStore::set_key` + `ShortcutInstaller` (常驻 QShortcut) |
| `ShortcutsViewModel::recompute_conflicts`              | `BindingStore::conflicts()` (纯函数, 可单测)                   |
| `ShortcutsViewModel::setData / update_binding`         | 删除; 改由 `rebind_requested` 驱动 draft                       |
| `PanelCoordinator::register_default_shortcuts`         | 组合根里的 `CommandCatalog::register_all(ctx)`                 |
| `ShortcutsPanel::sgn_*_config` (Apply/Restore/Default) | 面板内部对 draft 的操作 + 一次 `commit(draft)`                 |
| `MainWindow::act_*` + `MainWindow::on_open_file`       | service 创建 `QAction`; 主窗口仅 `menu->addAction(act)`        |

## 4. 迁移步骤

| 步骤 | 内容                                                                                                                                | 状态     |
| ---- | ----------------------------------------------------------------------------------------------------------------------------------- | -------- |
| 0    | 修掉映射错误: `RoleActionId` 取代 `idx.row()`; 信号改携带 `ActionId`; 关闭内联编辑; `rebind` 复用 `QShortcut`; 设置面板"选中即切页" | ✅ 已完成 |
| 1    | 引入 `ActionSpec` (含 `group`/`order`), 行序由声明表决定                                                                            | 待做     |
| 2    | `CommandRegistry` + `BindingStore` 取代 `ShortcutsController` (含冲突纯函数与持久化迁移)                                            | 待做     |
| 3    | 模型只读 + draft/commit + 定点 `dataChanged`                                                                                        | 待做     |
| 4    | `QAction` 统一菜单与快捷键, 消除 `on_open_file` 与 `import_files` 的分叉                                                            | 待做     |
| 5    | scope 收敛 (`Application` / `Window(host)`), `PanelCoordinator` 拆分, 配置迁移                                                      | 待做     |
| 6    | 补齐测试与文档                                                                                                                      | 待做     |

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

## 5. 测试计划 (步骤 6)

| 用例集                                 | 覆盖点                                                                         |
| -------------------------------------- | ------------------------------------------------------------------------------ |
| `test/controller/command_registry.cpp` | 注册顺序 -> `specs()` 顺序稳定 (与插入顺序无关但确定); 重复注册; `invoke` 分发 |
| `test/service/binding_store.cpp`       | `set_key`/`reset_to_defaults`; 持久化 round-trip; version 迁移                 |
| `test/service/conflicts.cpp`           | 同 scope 同键冲突; 不同 scope 不冲突; 空键/禁用不参与                          |
| `test/model/shortcuts_model.cpp`       | `RoleActionId` 映射; 定点 `dataChanged` 范围; draft -> commit 不改原快照       |

## 6. 风险与取舍

- **`QAction` vs `QShortcut`**: `QAction` 能同时喂菜单与快捷键, 是消除"两套实现"的关键;
  但菜单项的生命周期从 `MainWindow` 移到 service, 需要主窗口接受"外部注入 action"的写法。
- **即时生效 vs draft**: draft 更符合"Apply/Cancel"的 UI, 但改动期间要保证
  "改绑 -> 冲突判定 -> 提示"都是本地计算, 不触碰正在运行的绑定。
- **scope 收窄**: 从 5 种收敛到 2 种属于破坏性变更; 若确实需要"面板内快捷键",
  用 `Window(host)` 显式表达即可, 不需要新增枚举。
- **配置迁移**: `shortcuts.bindings` 的字段不变, 只加 `version`; 旧配置读入视为 v0。
