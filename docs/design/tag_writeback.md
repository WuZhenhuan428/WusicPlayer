# 标签写回 (Tag Writeback) 重新设计

> **状态**: 设计定稿, 待实现 · **最后更新**: 2026-11-13
>
> **相关文档**: [架构设计](../ARCHITECTURE.md) · [音频后端](../AUDIO_BACKEND.md) · [使用说明](../USAGE.md)
>
> **涉及模块**: `service/tag_writeback_service` · `core/utils/audio` · `core/player/{decoder,player_engine,device}` ·
> `view/{tag_edit_widget,side_panel}` · `model/{playlist,library}`

## 1. 背景

### 1.1 现状实现

当前存在**两条互不相干的写入口**:

| 入口 | 行为 | 实现位置 |
| --- | --- | --- |
| 属性面板 (标签编辑) | `stop()` → worker 线程写 → `play()` → `pause()` → `set_position()` | `service/tag_writeback_service.cpp` |
| 歌词面板「保存到标签」 | **UI 线程同步**写标签, 不通知播放层, 不刷新任何状态 | `view/side_panel/side_panel.cpp` |

两者最终都调用 `utils::audio::taglib_writeback()`。

### 1.2 代码层事实

| 事实 | 证据 | 后果 |
| --- | --- | --- |
| TagLib 保存 = **整个文件重写** | `utils::audio::taglib_writeback()` → `TagLib::FileRef::file()->save()`; ID3v2 位于音频前、FLAC 元数据块位于音频前、Ogg 需重写页 | 写入期间文件的**布局与长度都在变**, 不是"改几个字节" |
| 解码器整首播放期间**一直持有该文件** | `Decoder::init_decoder()` 打开 `AVFormatContext` 后常驻, 直到对象析构才 `avformat_close_input()` | 写与读可同时作用于同一文件 |
| 解码线程只在**包边界**检查中止标志 | `Decoder::thread_decode()` 的 `av_read_frame` 循环、`Decoder::decode()` 的写缓冲循环 | 置位 abort 不会打断正在进行的 `av_read_frame` |
| `PlayerEngine::stop()` **不释放文件** | 只做 `decoder_->stop()`(置 abort) + `ma_device_stop` + 清 ring buffer; 真正的 `join()` + 关闭 + 重建在 `set_url()` 里 | "停止后再写"仍与"未退出的解码线程 + 打开着的句柄"并发 |
| `Device::pause()` 就是 `ma_device_stop()`, `resume()` 就是 `ma_device_start()` | `core/player/device.cpp` | 设备重启 + 清缓冲 + 100 ms 预热 + 重新 seek ⇒ **可听断点** |
| 扫描器**不跳过隐藏文件** | `LibraryScanner::collect_audio_files()` 只按扩展名过滤 (`utils::audio::is_audio_file`) | 放在音乐目录里的临时副本会被当成新曲入库 |
| 标签编辑器提交的是**完整期望状态** | `TagEditWidget` 提交当前全部键 + 被删除的键(空 value list) | 可直接作为 delta 语义使用 |

### 1.3 观察到的故障

- **属性面板**: 保存时音频中断(设备 stop/start), 位置需快照-恢复; 但写入本身仍与解码器存在毫秒级竞态窗口 —— 即"看起来安全, 其实是靠时序巧合"。
- **歌词面板**: 播放中直接保存, 解码器继续读同一文件 → FFmpeg 报错、偶发爆音、**极少数崩溃**(读到被截断/移位的数据)。
- 两者都**没有正确的状态收敛**: 属性面板只更新了播放列表内存; 库数据库 (SQLite/FTS5) 未更新; 歌词面板什么都不更新。

结论: 现有实现不是"设计上安全", 而是"窗口足够小"。重新设计的核心是把**文件互斥与状态一致性**变成显式契约。

## 2. 目标与非目标

### 2.1 目标

1. **正确性**: 写标签期间, 任何读者(本进程解码器、库扫描、其他程序)都不会看到半写状态。
2. **不中断**: 写当前播放曲目的标签不应产生咔哒声、位置跳变、设备重启; 最差是一次极短静音。
3. **可靠性**: 写入串行、不占 UI 线程、可回滚可提示; 崩溃时**原文件绝不被破坏**。
4. **一致性**: 写成功后库数据库、播放列表内存与缓存、视图、侧栏元数据一次性收敛, 且 **`TrackId` 不变**。
5. **单一实现**: 所有入口(属性面板、歌词入库、未来的批量编辑)共用一条写入管线。

### 2.2 非目标

- 多实例并发编辑同一文件(依赖操作系统级建议锁, 不在本期范围)。
- 网络文件系统上的强一致性保证(`rename` 原子性、权限语义由挂载方式决定, 只做降级处理)。
- 跨进程共享的"谁在编辑"锁文件。

## 3. 核心模型: 原文件只读 + 草稿副本

### 3.1 不变式

| 编号 | 不变式 |
| --- | --- |
| **I1** | commit 之前, **原文件字节不变**; 解码器读到的永远是原文件 |
| **I2** | UI / 库数据库 / 播放列表缓存中的元数据**永远是最新的**(含未提交的草稿), 用户看不到"保存了但没生效" |
| **I3** | 同一路径的写入**串行**; 任意时刻一个路径最多只有一个草稿副本 |
| **I4** | 异常退出后: 原文件完好、草稿副本被清理、状态可自动收敛(按文件重同步) |

### 3.2 状态机 (按规范化的路径)

```
          save(非当前播放)                save(当前播放)
  Clean ────────────────────▶ Clean      Clean ──────────────▶ Pending(copy)
    ▲                                                              │
    │                                                              │ save(同路径)
    │                                                              ▼
    └──────────── commit (rename / delta 重放) ◀──────────── Pending(copy)
                                                                   │ 异常退出
                                                                   ▼
                                                         启动: 删副本 + 重同步 → Clean
```

## 4. 数据模型

### 4.1 `PendingEdit`

草稿副本只是暂存介质, **journal 里存的是语义化的 delta**:

```cpp
struct PendingEdit
{
    QString        path;        // 规范化后的原文件路径(唯一键)
    QString        temp_path;   // 同目录 .<basename>.wusic-edit.<ext>
    QMap<QString, QStringList> delta; // 累积修改: key → values (空 list = 删除该键)
    qint64         base_size;   // 创建副本时原文件的 size
    qint64         base_mtime;  // 创建副本时原文件的 mtime(秒)
    QDateTime      created_at;
};
```

**为什么必须存 delta 而不只是副本:**

1. **外部改动不丢**: commit 时对比原文件当前 `size/mtime` 与 `base_*`, 若已变化, 则以**提交时刻的原文件**为基底重放 `delta`, 而不是用旧快照覆盖。
2. **累积编辑**: 同一路径的第二次保存只需合并 delta(逐键 last-write-wins)并在副本上再次 `save()`, `taglib_writeback()` 的"读现有 props → 应用 key → save"天然幂等。
3. **回滚可行**: 提交失败/需要撤销时, 有完整信息把内存与数据库恢复成文件真实状态。

### 4.2 journal 持久化

- 位置: `QStandardPaths::AppDataLocation` 下的 `pending_writes.json`(与播放列表缓存同目录)。
- 内容: `PendingEdit` 数组。
- 读写时机: 每次进入/离开 `Pending` 状态; 进程启动时读取一次(见 §9)。

## 5. 写入路径判定

### 5.1 "是否当前播放"的判定

不能用 `PlayingState` 判断: `PlayerEngine::stop()` 之后解码器仍未释放(见 §1.2)。判定依据必须是**是否真的持有该文件的句柄**:

```cpp
// core/player/player_engine.h (新增)
[[nodiscard]] bool holds_file(const QString& normalized_path) const;
// decoder_ != nullptr && decoder_->filepath() == normalized_path
```

### 5.2 判定表

| 场景 | 处理路径 |
| --- | --- |
| 没有任何句柄持有该路径 | **直接写**: 复制 → 副本上保存 → 原子替换(§7) |
| 当前播放 / 已加载但暂停 / 已 `stop()` 但解码器未释放 | **草稿副本路径** (`Pending`) |
| 该路径已处于 `Pending` | 复用副本, 合并 `delta` |
| 该路径正被库扫描 / 标签解析读取 | 由路径级读写锁互斥(§10.4); 无法获取则退化为副本路径 |
| 只读文件 / 空间不足 / 目标不可写 | 直接失败并提示, 不创建副本 |

### 5.3 顺带修正 `stop()` 语义

建议把 `PlayerEngine::stop()` 改为**真释放**: `abort → join → decoder_.reset()`。

- `Player` 已保留 `loaded_track_path_`, 重播时 `set_url()` 会重新打开, 行为不变;
- 使"停止"成为合法的 commit 时点(§7), 不必等到切歌;
- 消除"逻辑停止但仍占用文件"这一最糟糕的中间态。

## 6. 临时文件规范

| 项目 | 规定 |
| --- | --- |
| 位置 | **与原文件同目录**(必须同文件系统, `rename` 才是原子的) |
| 命名 | `.<basename>.wusic-edit.<ext>`, 例: `.07 Bouncing Girl.wusic-edit.flac` |
| 扩展名 | **必须保留原扩展名**, 供 TagLib 判定容器类型 |
| 可见性 | 名字以 `.` 开头且含 `.wusic-edit.`, 用户可辨识、便于统一过滤 |
| 扫描排除 | `utils::audio::is_audio_file()` 与 `LibraryScanner::collect_audio_files()` 统一跳过含 `.wusic-edit.` 的条目(当前扫描器只按扩展名过滤, 不跳隐藏文件) |
| 拖拽排除 | 库浏览/文件拖入同样经过上述过滤, 不会把副本加入播放列表 |
| 清理 | 启动时按 journal 删除; 另在监视目录的直接子目录做一次"孤儿副本"廉价清理 |

## 7. 提交 (commit) 策略

### 7.1 平台策略

| 平台 / 文件系统 | commit 时机 | 说明 |
| --- | --- | --- |
| POSIX 且 `rename` 可覆盖已打开文件 | **副本写完后立即 commit**(Pending 窗口≈毫秒级) | `rename` 对已打开的 fd 透明: 解码器继续读旧 inode, 播放零中断, 崩溃丢失窗口最小 |
| Windows(句柄共享冲突) / fuseblk 等 `rename` 失败 | 推到**安全点**: 切歌、停止、退出, 或用户显式"立即应用" | 此时才需要 §8 的"释放 → 替换 → 重载" |
| 空间不足(2× 文件大小) | 退化为安全点 quiesce + 原地写(§8) | 用 `QStorageInfo::bytesAvailable` 预检 |

**无论采用哪种时机, "切歌时 flush 所有 Pending" 始终保留, 作为兜底检查点。**

### 7.2 commit 流程

```
1. 校验: 原文件仍存在、size/mtime 与 base_* 的比较结果
2. 若原文件未变 → fsync(副本) → rename(副本 → 原文件)
   若原文件已变 → 以当前原文件为基底重放 delta(结果写入新副本) → fsync → rename
3. fsync(父目录)                       // 保证 rename 落盘
4. 删除 journal 条目; 清内存中的 PendingEdit
5. LibraryManager::on_file_rewritten(path)   // 就地更新 size/mtime, TrackId 不变
6. 提交不改动任何元数据 ⇒ **不需要再刷新视图**(见 §11.4)
```

### 7.3 冲突与失败

| 情况 | 处理 |
| --- | --- |
| 原文件被外部删除/移动 | 不自动重建: 保留副本 + journal, 提示用户"原文件已不存在, 草稿保存在 X" |
| 重放 delta 失败(TagLib 报错) | 保留副本 + journal, 报错, 下一个安全点重试 |
| `rename` 失败(EACCES/EXDEV/EBUSY) | 保留副本 + journal, 退化为 §8 路径或下一个安全点重试 |
| 进程在 rename 之前崩溃 | 启动清理副本(§9), 原文件完好 |
| 进程在 rename 之后、journal 清理之前崩溃 | rename 已生效: 启动时发现副本不存在但 journal 有条目 → 只做 `on_file_rewritten` 与状态重同步, 不删原文件 |

## 8. 退化路径: 必须释放文件时

当 `rename` 不可用(Windows / 特殊挂载 / 用户强制"立即应用")而该路径正被解码器持有时, 由播放层提供一等公民 API, **不再由 UI 层拼装 `stop()/play()/pause()/set_position()`**:

```cpp
// core/player/player_engine.h (新增)
bool holds_file(const QString& normalized_path) const;
bool quiesce_file(const QString& normalized_path);  // abort → join → 关闭 fmt_ctx_(真正等线程退出)
bool reload_at(const QString& normalized_path, qint64 pos_ms, bool resume_playing);
```

规则:

1. **设备不停**: 只重建 decoder, `ma_device` 保持运行; 期间 ring buffer([config.h](../../src/core/player/config.h) 中 16384 帧 ≈ 0.37 s @44.1 kHz, 48 kHz 约 0.34 s)继续供给音频, 写超时则自然播完并由设备回调输出静音。
2. **状态复原**: `reload_at()` 负责 `position`、EQ 配置、播放/暂停状态; 若 `resume_playing == true` 则预填充 100 ms 后继续。
3. **失败可回滚**: `quiesce_file()` 成功但写入失败 → `reload_at(原位置)` 即可恢复播放, 不会留下"停着不动"的状态。
4. 该路径不得再使用"先 `stop()` 再写"的调用顺序(它既不释放文件, 又会重启设备)。

## 9. 崩溃、退出与恢复

### 9.1 正常退出

1. `QApplication::aboutToQuit` → `flush_all(timeout)`(例如 3 s): 对每个 `PendingEdit` 执行 §7.2。
2. 单个失败: **保留副本 + journal**, 退出前以非阻塞方式提示"以下文件的标签未能写入, 草稿保存在 …"。
3. 超时: 同失败处理(不阻塞用户退出)。

### 9.2 异常退出后的启动流程

```
读取 pending_writes.json
  ├─ 副本存在            → 删除副本(丢弃未提交修改)
  ├─ 副本不存在          → 说明 commit 已完成, 仅需状态重同步
  └─ 对每条记录:
       1) LibraryManager 重解析原文件 → 覆盖该路径在库数据库中的元数据
       2) 播放列表缓存(.*.wcpl)按文件真实元数据修正受影响的条目
       3) 清空 journal
另: 各监视目录直接子目录中的 .wusic-edit. 孤儿副本一并清理
```

### 9.3 与不变式的关系

- **I1/I4**: 副本的创建与丢弃都不触碰原文件。
- **I2**: 因为采用了"Pending 期间即时更新数据库"的策略(§10.1, 决策 D2), 崩溃后必须按文件重同步, 这正是 9.2 步骤 1–2 的职责。

## 10. 一致性

### 10.1 状态收敛点

写入成功后由**同一处**完成(取代现在属性面板/歌词面板各自为政的处理):

```
内存 TrackMetaData (各播放列表条目, 按规范化路径匹配所有引用)
  → 播放列表缓存 .wcpl (仅内容变化时写)
  → 库数据库行 (同一 TrackId 就地更新, 不改身份)
  → 视图分档刷新 (§11)
  → 侧栏 load_lyrics() / load_meta_data()
```

### 10.2 `TrackId` 保护

- commit 的 `rename` 会让同路径 `size/mtime` 变化: watcher 的目录事件可能触发一次增量扫描。
- 由于路径未变, 扫描归类为 `Modified` → **沿用 `TrackId`**; 但 rename 会产生"删除 + 新建"两个事件, 若恰好落在扫描窗口内仍可能被当成移动。
- 双重保险:
  1. commit 后主动调用 `LibraryManager::on_file_rewritten(path)`(就地更新 `size/mtime`, 不改 `TrackId`);
  2. 提交后对该路径开启**自我事件抑制窗口**(例如 5 s), 期间忽略 watcher 事件。

### 10.3 与扫描器的一致性

- 副本文件对扫描器不可见(§6)。
- 非当前播放的写入若采用原地写(空间不足的退化路径), 必须与扫描器读取互斥。

### 10.4 路径级读写锁

新增轻量 `MediaFileLockRegistry`:

```cpp
bool try_lock_write(const QString& path);   // 写入者
class ReadGuard;                            // 扫描器 / 标签解析
```

- 扫描器在解析单个文件期间持读锁; 写入者持写锁。
- 写入者在拿不到写锁时(扫描进行中)选择: 短暂等待(≤200 ms)或退化为副本路径, 不阻塞 UI。

## 11. 元数据刷新的分档策略

### 11.1 判据不是"歌词 vs 其他"

`lyrics` 本身就是 DSL 的合法属性(`DSL.md` 的属性表包含 `lyrics`), 因此**歌词也可能参与排序/分组**。正确判据是:

> **改动字段集合 ∩ 当前布局依赖字段集合 = ∅ ⇒ 不重建**

### 11.2 三类刷新

| 条件 | 动作 |
| --- | --- |
| 命中排序 / 分组 / bucket / DSL 表达式使用的字段 | `rebuild_async()`(唯一会改变行序与分组的动作) |
| 仅命中当前显示的列 | 精确 `emit dataChanged(row, row)`(用 `find_track_index` 定位) |
| 两者都不命中(典型: 只改歌词且歌词未参与布局、也不是列) | **不动视图** |

### 11.3 依赖字段的收集

- `PlaylistLayoutBuilder` 新增 `dependent_types()`: 遍历 sort 规则、group 规则、bucket 条件与 DSL AST 中出现的字段, 收集为 `QSet<SortType>`。
- 视图模型新增 `displayed_types()`: 由 `columns_` 得出。
- 由 delta 反查 `SortType`: 复用 `gMapStrToSorttype`; `LYRICS` 等不在 `SortType` 中的键视为"仅存储"。
- 媒体库侧(`LibraryBrowseModel`)同理: 分组依赖 `artist/album/genre/folder/year` 与 DSL 字段, 命中 → `refresh()`, 否则仅 `dataChanged` 或不动。

### 11.4 与草稿副本的关系(正交)

- 布局刷新只看**内存元数据**, 与"磁盘上是否存在副本"无关。
- commit 只处理**字节**, 不改变任何元数据, 因此 **commit 之后不需要再刷新视图**。
- 唯一联动: commit 失败或需要回滚时, 用 delta 的逆操作 + 原始 meta 快照恢复, 然后做一次完整刷新。

### 11.5 附带收益

修复现状问题: 保存任意标签都会触发整表重建 → 列表跳顶、滚动位置与展开状态丢失。改造后只有真正影响布局的字段才重建。

## 12. 各入口的改造

| 入口 | 改造后行为 |
| --- | --- |
| 属性面板 (`TagEditWidget`) | 只提交 delta; 不再调用 `stop()/play()/pause()/set_position()`; 当前曲目走副本路径 ⇒ 编辑当前播放曲目的标签**完全无感** |
| 歌词面板「保存到标签」 | 保留"无默认保存, 全部手动指定"的交互; 但写入改为走统一写入者(不再 UI 线程同步写) |
| 歌词面板「保存到源文件 / 另存为」 | 不变(写 `.lrc` sidecar, 不涉及音频文件) |
| 未来: 库浏览批量编辑、拖拽歌词 | 复用同一入口 |

## 13. 接口与职责

### 13.1 职责划分

| 层 | 职责 |
| --- | --- |
| `service/tag_writeback_service` | **唯一写入口**: 判定路径、创建/复用副本、维护 journal、调度 commit、驱动状态收敛 |
| `service/pending_tag_store` (新) | journal 持久化与查询(可内嵌于上者) |
| `core/player` | 只读文件持有者: `holds_file` / `quiesce_file` / `reload_at` |
| `core/utils/audio` | 无状态的 TagLib 读写(原地保存到指定路径) |
| `model/library` | `on_file_rewritten(path)`; metadata 更新 API |
| `model/playlist` | 按路径更新条目元数据; 分档刷新 |
| `view` | 只发请求、只收信号 |

### 13.2 API 草图

```cpp
// service/tag_writeback_service.h
enum class WriteOrigin { PropertyPanel, LyricsPanel, Batch };

struct TagWriteRequest
{
    QString                    path;   // 任意形式, 内部规范化
    QMap<QString, QStringList> delta;  // 空 list = 删除该键
    WriteOrigin                origin = WriteOrigin::PropertyPanel;
};

class TagWritebackService : public QObject
{
    Q_OBJECT
public:
    void submit(TagWriteRequest request);          // 异步; 内部判定 copy / direct
    [[nodiscard]] bool has_pending() const;
    void flush_all(std::chrono::milliseconds timeout);   // 切歌 / 停止 / 退出

signals:
    void sgn_write_finished(const QString& path, bool ok, const TrackMetaData& refreshed);
    // changed 仅包含实际变化的字段类型, 供视图分档刷新
    void sgn_meta_updated(const QString& path, const TrackMetaData& refreshed,
                          const QSet<SortType>& changed);
};
```

```cpp
// model/playlist/playlist_view_model.h (新增)
void on_meta_updated(const QVector<EntryId>& ids, const QSet<SortType>& changed);

// model/library/library_browse_model.h (新增)
void on_meta_updated(const QStringList& paths, const QSet<SortType>& changed);

// model/library/library_manager.h (新增)
void on_file_rewritten(const QString& normalized_path);  // 更新 size/mtime, TrackId 不变
```

## 14. 关键时序

### 14.1 播放中保存歌词 (POSIX, 立即提交)

```
UI        : submit({path, {"LYRICS": [text]}})
Writer    : holds_file(path) == true  → 走副本路径
          : copy(path → .x.wusic-edit.flac)            (worker)
          : TagLib 在副本上应用 delta → fsync
          : journal[path] = {temp, delta, base_size, base_mtime}
          : emit sgn_meta_updated(...)                 ← 用户立刻看到新歌词
          : rename(temp → path) + fsync(dir)           ← 解码器仍读旧 inode, 播放无感
          : journal 清空 → on_file_rewritten(path)
视图      : changed={LYRICS} ∩ 布局依赖 = ∅ → 不重建, 不动列表
```

### 14.2 播放中保存 artist (影响分组)

```
同上, 直到 emit sgn_meta_updated
视图      : changed={ARTIST} ∈ 分组依赖 → 恰好一次 rebuild_async()
播放      : 当前曲目的 EntryId 未变, 播放不受影响
```

### 14.3 Windows 或 rename 失败

```
Writer    : 进入 Pending, 保留副本与 journal
切歌/停止/退出 (安全点)
          : PlayerEngine::quiesce_file(path)   (join + 关文件)
          : rename / 原地写
          : PlayerEngine::reload_at(path, pos, resume)   (设备不重启)
          : on_file_rewritten(path), journal 清空
```

### 14.4 异常退出恢复

```
启动: 读 journal
  → 删除 .x.wusic-edit.flac
  → 对每个 path: 重解析原文件 → 覆盖库数据库行 → 修正播放列表缓存
  → 清空 journal
```

## 15. 失败模式与降级矩阵

| 失败点 | 影响 | 降级/恢复 |
| --- | --- | --- |
| 副本创建失败(空间/权限) | 无法走草稿路径 | 报错并提示; 当前曲目场景下不提供"暂停后重试"的隐式行为 |
| 副本保存失败 | 副本可能损坏 | 删除副本, 原文件不受影响, 报错 |
| 磁盘满(提交阶段) | `rename` 失败 | 保留副本 + journal, 安全点重试 |
| `rename` 不支持(EACCES/EXDEV/EBUSY) | 无法原子替换 | 退化到 §8 路径(需要时释放解码器) |
| 原文件被外部修改 | 直接 rename 会丢外部改动 | 以当前原文件为基底重放 delta |
| 原文件被外部删除 | 无目标可替换 | 保留副本 + journal, 提示用户 |
| 写后文件不可解析 | 可能损坏原文件 | 写前校验(重新 `avformat_open_input`); 失败则回滚(保留 rename 前的 `.bak` 直到校验通过) |
| 退出时 flush 超时 | 草稿未落盘 | 保留副本 + journal, 提示路径 |
| 崩溃于 rename 与 journal 清理之间 | journal 残留 | 启动时检测副本不存在 → 仅做状态重同步 |

## 16. 测试计划

### 16.1 单元/集成测试 (Catch2, 纳入 `test/`)

| 用例 | 断言 |
| --- | --- |
| 非当前播放写入 | 原路径内容更新; `TrackId` 不变; 无副本残留; journal 清空 |
| 当前播放写入 | 原文件 `size/mtime` 不变; 副本存在; 播放线程无重建(计数为 0) |
| 连续两次写入同一路径 | 同一副本; delta 合并正确(逐键 last-write-wins) |
| commit(POSIX 立即) | 副本消失; 内容 = 期望; 已持有的读句柄仍可完整读到旧内容 |
| commit 时原文件被外部修改 | 外部改动保留 + delta 生效 |
| 模拟崩溃(不 commit 直接退出) | 上次副本被清理; DB/缓存收敛到文件真实值 |
| 只改歌词 | 视图 `modelReset` 计数 = 0, `dataChanged` 计数 = 0 |
| 改 artist(参与分组) | `modelReset` 计数 = 1, 行序正确 |
| 空间不足 / 只读文件 | 明确失败, 原文件字节不变(校验哈希) |
| 扫描器可见性 | `.wusic-edit.` 副本永不进入库索引与拖拽源 |

### 16.2 手工验证

- 真实播放中保存歌词: 无爆音、无位置跳变、FFmpeg 无错误日志(可作为回归指标统计)。
- `/mnt/win_c`(fuseblk) 与普通 ext4 各验证一次 rename/退化路径。
- Windows 下验证"切歌时提交"。

## 17. 分期落地

| 阶段 | 内容 | 验收标准 |
| --- | --- | --- |
| **1. 统一写入者** | `TagWritebackService` 重写: `submit()` / journal / 副本路径; 歌词面板接入; 删除 `stop()/play()/pause()/set_position()` 拼装; 统一状态收敛 | 播放中保存歌词/标签无中断、无 FFmpeg 错误; 库与列表元数据即时正确 |
| **2. 提交与恢复** | 原子替换 + delta 重放 + `on_file_rewritten` + 启动清理/重同步 + 退出 flush | 崩溃后原文件完好、状态收敛; `TrackId` 不漂移 |
| **3. 播放层 API** | `holds_file` / `quiesce_file` / `reload_at`; `stop()` 改为真释放; Windows 退化路径 | Windows/fuseblk 下切歌提交无异常 |
| **4. 分档刷新** | `dependent_types()` + `on_meta_updated()`(播放列表/媒体库) | 只改歌词不重建; 改布局字段恰好重建一次; 滚动位置保持 |

## 18. 决策记录

| 编号 | 决策 | 理由 |
| --- | --- | --- |
| D1 | POSIX 下**副本写完即 commit**, Windows/失败退化到安全点 | `rename` 对已打开 fd 透明 ⇒ 零中断、Pending 窗口最小、崩溃丢失最少 |
| D2 | Pending 期间**即时更新库数据库/缓存**, 崩溃后按文件重同步 | 用户立刻看到新元数据, 库搜索也能命中; journal 提供精确回滚范围 |
| D3 | 所有写入**统一使用原子替换**(copy → save → rename), 空间不足才原地写 | 一套代码覆盖两条路径; 避免 TagLib 原地写失败导致文件损坏 |
| D4 | `PlayerEngine::stop()` 改为**真释放**(abort → join → reset) | 消除"逻辑停止但仍占用文件"的中间态, 使"停止"成为合法提交点 |
| D5 | journal **存 delta**(而非仅副本) | 支持外部改动后的 delta 重放、累积编辑与回滚 |
| D6 | 歌词面板保留"无默认保存、全部手动指定" | 用户偏好歌词写入文件; 播放中默认写 sidecar 的隐式行为不引入 |
| D7 | 视图刷新按"**改动字段 ∩ 布局依赖字段**"分档 | 修正"歌词 vs 其他"的错误切分(歌词可参与 DSL 布局), 同时修复跳顶问题 |

## 19. 风险与限制

- **硬链接**: `rename` 会断开硬链接(指向旧 inode 的另一个名字仍是旧内容)。可在写入前检测 `st_nlink > 1` 并退化到原地写。
- **磁盘占用**: 原子替换需要 2× 文件大小(瞬时)。大文件(> 1 GB)建议预检空间并退化。
- **网络/特殊文件系统**: `rename` 原子性、`fsync` 语义取决于挂载方式; fuseblk 对打开中的文件 rename 可能失败 → 走退化路径。
- **多实例**: 两个 WusicPlayer 同时编辑同一文件, journal 互相不可见; 本期通过 commit 时的 `base_*` 校验降低风险, 但不提供跨进程锁。
- **外部程序**: 其他播放器若在写入窗口内读取该文件, 原子替换对它们同样安全(读到旧或新, 不会读到半写)。
- **杀毒/索引服务**: Windows 上可能短暂占用目标文件, 使 rename 失败 → 安全点重试。

## 20. 附录: 涉及的代码位置

| 位置 | 现状职责 | 改造方向 |
| --- | --- | --- |
| [service/tag_writeback_service.cpp](../../src/service/tag_writeback_service.cpp) | 属性面板保存编排(含 stop/play 拼装) | 重写为唯一写入口 + journal + commit 调度 |
| [service/tag_writeback_service.h](../../src/service/tag_writeback_service.h) | 服务声明 | 新增 `submit()` / `flush_all()` / 信号 |
| [core/utils/audio.cpp](../../src/core/utils/audio.cpp) | `taglib_writeback()`(原地保存) | 保持不变, 作为"在指定路径上保存"的原子操作 |
| [core/player/decoder.cpp](../../src/core/player/decoder.cpp) | 持有 `AVFormatContext` | 暴露 `filepath()`, 供 `holds_file()` 使用 |
| [core/player/player_engine.cpp](../../src/core/player/player_engine.cpp) | `stop()` 不释放 / `set_url()` 重建 | 新增 `holds_file` / `quiesce_file` / `reload_at`; `stop()` 真释放 |
| [core/player/device.cpp](../../src/core/player/device.cpp) | `pause()` = `ma_device_stop()` | 退化路径不再停设备 |
| [view/tag_edit_widget/tag_edit_widget.cpp](../../src/view/tag_edit_widget/tag_edit_widget.cpp) | 提交完整期望状态 | 保持提交语义, 经服务写入 |
| [view/side_panel/side_panel.cpp](../../src/view/side_panel/side_panel.cpp) | UI 线程同步写歌词标签 | 改为 `submit()`, 并接收 `sgn_meta_updated` 刷新侧栏 |
| [model/playlist/playlist_layout.cpp](../../src/model/playlist/playlist_layout.cpp) | 布局构建 | 新增 `dependent_types()` |
| [model/library/library_scanner.cpp](../../src/model/library/library_scanner.cpp) | 按扩展名收集文件 | 增加 `.wusic-edit.` 过滤 + 读锁 |
| [model/library/library_manager.cpp](../../src/model/library/library_manager.cpp) | 扫描/对账 | 新增 `on_file_rewritten()` + watcher 自我事件抑制 |
