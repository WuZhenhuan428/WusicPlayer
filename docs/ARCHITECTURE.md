# WusicPlayer 架构设计

> 面向新读者与维护者的架构说明; 所有内容描述**当前**实现。
> 模块级设计 (实施中或已落地) 见 [`docs/design/`](design/).

## 1. 总览

WusicPlayer 采用受 MVC 启发的**分层架构**, 自底向上为: 

```
view -> controller -> service -> model -> core
```

- **core**: 不依赖业务的最底层基础设施 (类型, 音频引擎, 配置, 主题, 工具)
- **model**: 纯数据与视图模型, 无 UI 依赖
- **service**: 跨模块业务逻辑 (播放编排, 库交互, 标签写回, 主题应用, 恢复)
- **controller**: 视图与模型/服务之间的桥梁 (播放, 列表, 快捷键, 搜索后端)
- **view**: Qt Widgets UI 组件

顶层另有**组合根** `AppController` (`src/app_controller.*`) 与 **面板编排** `PanelCoordinator` (`src/panel_coordinator.*`) , 不属于任何库, 编译进可执行目标.

```
src/
├── app_controller.*        # 组合根:new + connect
├── panel_coordinator.*     # 浮动面板(设置/搜索/EQ/快捷键)生命周期与快捷键注册
├── controller/             # wusic_controller
├── core/                   # wusic_core
├── model/                  # wusic_model
├── service/                # wusic_service
├── view/                   # wusic_view
└── static/                 # Qt 资源(图标/图片)
include/
└── plugin/                 # 外部插件接口(仅对外暴露的头文件)
thirdparty/
├── headeronly/             # 手动管理的 header-only 库(如 miniaudio.h)
└── magic_enum/             # 枚举反射(子模块)
```

## 2. 分层细节

### core (`src/core/`)
- `types.h` - 全局身份类型与数据结构
  - `TrackId` (库级曲目身份) , `EntryId` (播放列表条目身份) , `PlaylistId` (播放列表身份)
  - `Track` / `TrackMetaData`, `SearchQueryMode`, 拖拽 MIME 常量等
  - `TableColumn` (表格列定义) 与 `IColumnEditable` (可编辑表头接口)
- `player/` - 播放引擎 (FFmpeg 解码 + miniaudio 输出) : `player` / `player_engine` / `decoder` / `device`
- `config_manager/` - JSON 配置持久化 (`IConfigurable` 接口 + `ConfigManager` 单例)
- `theme/` - 主题引擎 (QStyle 渲染 + 插件) : `ThemeManager`, `WusicProxyStyle`, 内置主题
- `lyrics/` - 本地 LRC 歌词解析: `LrcParser` (时间轴/元数据/词同步, 自动检测并转换为 UTF-8)
- `lyrics_fetcher/` - 网络歌词获取 (网易云)
- `utils/` - `audio.hpp` (TagLib 标签/封面解析) , `path.hpp` (路径规范化) , `file.hpp` (原子写入) ,
  `meta.hpp` (`SortType` → 元数据字段值) ,
  `media_file.hpp` (staging 命名 / 预检 / 原子提交 / 容器探测 / 残留清扫) ,
  `lyrics.hpp` (歌词来源 → 保存计划: 标签 / 同名 sidecar / 外部文件) ;
  `meta.hpp` 内含 pattern 的解析与格式化 (`${属性}` 占位符, 未知属性按字面量保留)

### model (`src/model/`)
- `playlist/` - 播放列表数据层
  - `Playlist` (条目容器) , `PlaylistRepo` (列表存储/缓存) , `PlaylistManager` (门面, 含跨列表添加/排序) , `PlaylistViewModel` (分组树视图模型, 含拖拽 mimeData / 列编辑)
- `library/` - 音乐库
  - `LibraryRepo` (SQLite + FTS5) , `LibraryManager` (门面) , `LibraryScanner` (增量扫描) , `LibraryFileWatcher`, `LibraryBrowseModel` (媒体库分组浏览, 含拖拽 mimeData / 列编辑)
  - 扫描的内容校验 (扩展名粗筛 + 容器识别) 设计见 [`design/library_scan_validation.md`](design/library_scan_validation.md)
- `playback_queue/` - 现在播放队列 (`PlaybackQueue` + `PlaybackQueueService`)
- `search_model/`, `shortcuts_view_model/` - 搜索与快捷键的视图模型

### service (`src/service/`)
- `playback_service` - 播放生命周期: `handle_play_track_request` (读文件 -> 更新封面/歌词/元数据面板)
- `playback_restore_service` - 启动时恢复播放状态
- `library_interaction_service` - 播放列表树 / 歌曲表右键动作, 批量操作, 拖拽落点接线
- `tag_writeback_service` - 元数据写回文件 (唯一写入口: pending 只存 delta + journal;
  提交时同目录 staging → 应用 delta → fsync → 校验 → 原子 rename; 写后统一收敛)
  + `pending_tag_store` (journal 持久化), 详见 [`design/tag_writeback.md`](design/tag_writeback.md)
- `theme_service` - 主题应用与外部插件扫描
- `display_text_service` - 窗口标题 / 托盘提示: 持有 pattern(IConfigurable, sub_key `display_text`),
  随切歌格式化并广播 `sgn_display_text_changed` (由组合根写到窗口标题与托盘提示)

### controller (`src/controller/`)
- `playback_controller` - 播放编排 (状态/位置/音量/设备/EQ)
- `playlist_controller` - 播放列表增删改查, 播放, 跨列表复制, 拖动排序, 内联重命名
- `shortcuts_controller` / `status_bar_controller`
- `search_backend/` - 搜索后端抽象 (`ISearchBackend`) 与实现 (`InMemorySearchBackend` 播放列表内, `LibrarySearchBackend` 库)

### view (`src/view/`)
- `main_window.*` - 主窗口外壳, 菜单栏与系统托盘
- `playlist_tree/` - 播放列表树 (单击选中 / 双击切换 / 慢单击内联重命名 / 右键 / 拖动排序 / 接收拖入)
- `song_table/` - 当前列表歌曲表 (单选/多选右键 / 组节点箭头 / 接收拖入 / 拖拽源)
- `library_browser/` - 媒体库浏览 (右键 / 表头列编辑 / 拖拽源 / 双击播放; 组标题跨列显示)
- `common/` - 视图共用菜单工具: `view_menus` (复制当前位置文本 / 表头列编辑菜单)
- `control_bar/`, `side_panel/` (歌词来源标记 + 按来源保存) , `desktop_lyrics_widget/`, `eq_widget/`,
  `settings_panel/` (含 `display/` 显示样式页) , `search_panel/`, `dialogs/`, `tag_edit_widget/`

## 3. 关键机制

### 3.1 播放请求链路
所有播放最终汇入 `MainWindow::sgn_play_track_requested`:

```
来源(双击/搜索/上下一首/打开文件)
  -> PlaybackService::handle_play_track_request(filepath)
  -> PlaybackController::read(filepath)          // 实际播放
  -> SidePanel::load_cover / load_meta_data      // 面板更新
```

- **列表内播放**: 先 `PlaylistController::locate_filepath` (更新 context -> song table 高亮) , 再播放
- **库直播 / 外部播放**: 曲目不在列表, 元数据走 `parse_to_local_meta` 文件标签兜底
- **现在播放队列** (`PlaybackQueueService`) 作为多播放来源 (媒体库/外部) 的入队即播入口, emit `sgn_play_requested`

### 3.2 音乐库搜索 (FTS5)
`LibraryRepo::search` 两段式:
1. **FTS5 前缀优先**: 按空白 (含全角) 分词, 每 token `"tok"*` AND, bm25 排序
2. **LIKE 子串兜底**: 无命中时每 token `%tok%` 在文本列 (title/artist/album/album_artist/genre) 子串匹配

这使 CJK (UTF-16 下连续字符为单 token) 与英文均支持前缀 + 子串.

### 3.3 拖拽 (列表与媒体库互通)
- **MIME**:
  - `application/x-wusic-library-tracks` - 库曲目 (TrackId JSON 数组) , 源为 `LibraryBrowseModel`
  - `application/x-wusic-playlist-entries` - 列表条目 (`{src, ids}`) , 源为 `PlaylistViewModel`
- **目标**: `PlaylistTreeDropView` (落到列表项 -> 添加/复制；背景忽略) , `SongTableDropView` (落到 -> 添加到当前列表)
- 库浏览多选: 全组节点 或 全曲目行 有效；混合 -> 拒绝并记录日志

### 3.3.1 表头列编辑 (播放列表与媒体库共用)
- 接口 `IColumnEditable` (`core/types.h`: `get_columns` / `insert_column` / `remove_column` / `rename_column` / `pinned_column_count`) 由 `PlaylistViewModel` 与 `LibraryBrowseModel` 实现
- 菜单与对话框 (`WInsertColumnDialog` / `WColumnIndexDialog`) 由 `view_menus::exec_column_edit_menu` 统一弹出, 两个列表行为一致
- `pinned_column_count()` 声明起始固定列: 播放列表为 1 (第 0 列是"正在播放"标识), 媒体库为 0; 索引范围由它决定, 菜单与服务端(模型)都按此拦截
- 插入对话框的类型项以 `SortType` 存在 item data 中, **不按显示文本反查**(显示文本会随语言翻译)
- 媒体库的列定义随 `library_browser` 配置持久化(字段名反查 `gMapStrToSorttype`)

### 3.4 配置持久化
`IConfigurable` 接口 (`load_from_json` / `save_to_json` / `config_sub_key`) , `ConfigManager` 统一读写 `WusicPlayer.json`. 注册的模块见各 `config_sub_key()` 返回值 (`window`, `playback`, `playlist`, `song_table_view`, `library_browser`, `search_panel` 等).

### 3.5 主题系统
`ThemeManager` 统一管理三类主题: `QStyleFactory` 样式键(含 Qt `QStylePlugin`, 放在 `<app>/styles/` 或 `<app>/plugins/styles/`)、内建主题与实现 `IThemePlugin` 的纯数据主题插件(放在 `<app>/plugins/` 下, 由 `PluginManager` 加载)。`QStylePlugin` 直接使用完整 `QStyle`; 主题插件只提供 `ThemePalette` 数据, 由内置 `WusicProxyStyle`(基础样式 Fusion)解析绘制。无法解析配置时回退内建主题。详见 [`design/theme_system.md`](design/theme_system.md).

### 3.6 音乐库增量扫描与刷新对账
- 扫描在 worker 线程执行并分批回报; 快照 (`LibrarySnapshot`: 路径 → size/mtime/TrackId) 由 `LibraryManager` 在主线程采集
- 扫描请求串行化: 同一时刻只跑一轮, 期间到达的请求在结束后用最新快照续跑, 避免过期快照把未变化的文件当"新增"重写条目 (TrackId 漂移)
- 两种模式:
  - **增量** (`scan_folder`, 文件监视器/新增目录): 磁盘上消失的文件发 `Missing`, 只标灰不删除
  - **全量对账** (`start_scan`, 刷新媒体库/启动/定时): 磁盘上消失且根目录可用的条目发 `Removed` → 内存与 SQLite 一并删除; 若库中仍存在同源 (size/mtime/后缀一致, 同名优先) 的存活条目, 视为历史重复, 同时 emit `sgn_track_merged` 让播放列表把引用改指存活条目后再删旧行
- 变化分类: `Added` / `Modified` (保留 TrackId) / `Moved` (旧路径消失且新文件同源, 保留 TrackId) / `Missing` / `Removed`
- `Moved`/`Removed` 的 SQLite 写入见 `LibraryRepo::move_track` / `remove_tracks` (单事务; 批量清理复用预编译语句)
- 快照携带 `missing` 标记: 文件恢复后即使大小/mtime 未变也会重新上报并清除缺失标记 (否则重命名往返后条目会永久标灰)
- **根目录缺失独立标注**: 根目录不存在, 或本次扫不到音频而库内仍有该根下曲目 (典型: 外置盘未挂载、挂载点目录仍在但为空) → 该根标记为缺失 (`watched_folders.missing`, 内存侧 `LibraryManager::missing_roots()`), 其曲目既不做缺失标记也不删除, 等根恢复后再对账

### 3.7 快捷键 (命令) 系统
- 行为以**命令**声明: 组件实现 `ICommandContributor` (`command_specs` + `bind_commands`, `core/command`), 组合根一次性收集后 `seal()`, 之后命令表固定
- `CommandService` (`service/command`) 持有命令表与键位存储 (`BindingStore`), 负责冲突判定与分发; 快捷键由 `ShortcutsController` 以常驻 `QShortcut` 安装
- 字符串 id (`<域>.<动作>`) 写入配置, 面板行序由 (分组, 组内序号, id) 决定, 与注册顺序无关
- 菜单/托盘/按钮**不**复用命令的 `QAction`, 各自就地构造并直接调用实现方法 (详见设计文档中的取舍)
- 详见 [`design/shortcut_architecture.md`](design/shortcut_architecture.md)

### 3.8 播放列表
- 三种身份分离: `TrackId`(库曲目) / `EntryId`(列表条目) / `PlaylistId`(列表); 条目记录来源(库引用或外部)与元数据快照
- 每个列表一个 `.wcpl` 缓存文件; 条目只存加入顺序, **展示顺序由布局计算**(分组规则/排序规则/DSL), 计算在 worker 线程完成并按 token 丢弃过期结果
- 库变更后: 刷新库引用条目的元数据与路径、外部条目自动升级为库引用、缺失只标灰(清理需显式操作)
- 删除/缺失翻转走行级更新, 不 reset 模型(保留滚动与展开); 播放状态放在 `PlaylistContext`, 不写入列表数据
- 详见 [`design/playlist.md`](design/playlist.md)

## 4. 命名约定
- 代码内命名规则详见 [docs/CONDING_STYLE.md](./CODE_STYLE.md)
- 文件 / 路径 —— snake_case（`playlist_manager.cpp`、`settings_panel/`）

## 5. 构建与测试

- 依赖 / 平台构建 / 测试: 见 [`BUILDING.md`](BUILDING.md)
- 测试框架: Catch2 v3 (git submodule `thirdparty/Catch2`); `test/` 下目录与文件名镜像所测源文件
  (如 `test/dsl/parser.cpp` ↔ `src/core/dsl/parser.h`), 每个文件一个可执行文件 + 一个 ctest 用例;
  入口 `test/support/main.cpp` 负责构造 `QCoreApplication` 后进入 Catch2 会话
- CMake 组织: 根 `CMakeLists.txt` 只做全局配置与编排, 其余拆分到 `cmake/`:
  - `dependencies/<lib>.cmake` — 每个第三方依赖一个脚本 (`qt6`/`ffmpeg`/`taglib`/`openssl`/`zlib`/`threads`/`magic_enum`/`uchardet`/`qtsingleapplication`)
  - `qt_i18n.cmake` — lupdate/lrelease 与 `.qm` 部署
  - `test.cmake` — Catch2 引入与 CTest 注册 (`WUSIC_BUILD_TESTS=OFF` 时跳过)
  - `sanitize.cmake` / `gprof.cmake` — 可选的插桩开关
