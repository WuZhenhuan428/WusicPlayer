# 标签写回 (Tag Writeback) 重新设计

> **状态**: 阶段 1–4 已实现 (POSIX 已验证; Windows 退化路径未在实机验证) · **最后更新**: 2026-11-13
>
> **相关文档**: [架构设计](../ARCHITECTURE.md) · [音频后端](../AUDIO_BACKEND.md) · [使用说明](../USAGE.md) · [库扫描内容校验](library_scan_validation.md)
>
> **修订**: 2026-11-13 初稿 · 2026-11-13 修订 (pending 只存 delta / staging 仅存于提交窗口, 见 D8/D9)
>
> **涉及模块**: `service/tag_writeback_service` · `core/utils/audio` · `core/player/{decoder,player_engine,device}` ·
> `view/{tag_edit_widget,side_panel}` · `model/{playlist,library}`

## 1. 背景

### 1.1 现状实现

当前存在**两条互不相干的写入口**:

| 入口                   | 行为                                                               | 实现位置                            |
| ---------------------- | ------------------------------------------------------------------ | ----------------------------------- |
| 属性面板 (标签编辑)    | `stop()` → worker 线程写 → `play()` → `pause()` → `set_position()` | `service/tag_writeback_service.cpp` |
| 歌词面板「保存到标签」 | **UI 线程同步**写标签, 不通知播放层, 不刷新任何状态                | `view/side_panel/side_panel.cpp`    |

两者最终都调用 `utils::audio::taglib_writeback()`。

### 1.2 代码层事实

| 事实                                                                           | 证据                                                                                                                            | 后果                                                       |
| ------------------------------------------------------------------------------ | ------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------- |
| TagLib 保存 = **整个文件重写**                                                 | `utils::audio::taglib_writeback()` → `TagLib::FileRef::file()->save()`; ID3v2 位于音频前、FLAC 元数据块位于音频前、Ogg 需重写页 | 写入期间文件的**布局与长度都在变**, 不是"改几个字节"       |
| 解码器整首播放期间**一直持有该文件**                                           | `Decoder::init_decoder()` 打开 `AVFormatContext` 后常驻, 直到对象析构才 `avformat_close_input()`                                | 写与读可同时作用于同一文件                                 |
| 解码线程只在**包边界**检查中止标志                                             | `Decoder::thread_decode()` 的 `av_read_frame` 循环、`Decoder::decode()` 的写缓冲循环                                            | 置位 abort 不会打断正在进行的 `av_read_frame`              |
| `PlayerEngine::stop()` **不释放文件**                                          | 只做 `decoder_->stop()`(置 abort) + `ma_device_stop` + 清 ring buffer; 真正的 `join()` + 关闭 + 重建在 `set_url()` 里           | "停止后再写"仍与"未退出的解码线程 + 打开着的句柄"并发      |
| `Device::pause()` 就是 `ma_device_stop()`, `resume()` 就是 `ma_device_start()` | `core/player/device.cpp`                                                                                                        | 设备重启 + 清缓冲 + 100 ms 预热 + 重新 seek ⇒ **可听断点** |
| 扫描器**不跳过隐藏文件**                                                       | `LibraryScanner::collect_audio_files()` 只按扩展名过滤 (`utils::audio::is_audio_file`)                                          | 放在音乐目录里的临时文件(staging 副本)会被当成新曲入库     |
| 标签编辑器提交的是**完整期望状态**                                             | `TagEditWidget` 提交当前全部键 + 被删除的键(空 value list)                                                                      | 可直接作为 delta 语义使用                                  |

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

## 3. 核心模型: 原文件只读 + 未提交修改(delta)

### 3.1 不变式

| 编号   | 不变式                                                                                             |
| ------ | -------------------------------------------------------------------------------------------------- |
| **I1** | commit 之前, **原文件字节不变**; 解码器读到的永远是原文件                                          |
| **I2** | UI / 库数据库 / 播放列表缓存中的元数据**永远是最新的**(含未提交的修改), 用户看不到"保存了但没生效" |
| **I3** | 同一路径的写入**串行**; 任意时刻一个路径最多只有一条待提交记录(delta)                              |
| **I4** | 异常退出后: 原文件完好、未提交修改被丢弃、状态可自动收敛(按文件重同步)                             |
| **I5** | 未提交期间**不产生任何额外文件**; 只有 commit 的毫秒级窗口内存在一个 staging 文件                  |

### 3.2 为什么 pending 只存 delta, 不保留整文件副本

早期方案是"当前播放曲目创建副本并修改, 切歌时同步替换"。改为只存 delta 后, 同样的保证仍然成立, 并消除以下副作用:

| 维度                   | 长驻副本                        | 只存 delta(本方案)                  |
| ---------------------- | ------------------------------- | ----------------------------------- |
| pending 期间的磁盘占用 | 1× 文件大小(大文件可能几 GB)    | 几 KB(journal 文本)                 |
| 音乐目录污染           | 崩溃/强杀后残留 `.wusic-edit.*` | 正常运行时没有任何额外文件          |
| "只有一个副本"的前提   | 需要成立                        | 不需要(delta 可并列多条)            |
| 文件系统约束           | 副本必须与源同设备              | 只有 commit 时的 staging 需要同设备 |
| 提前验证可写性         | 创建副本即可验证                | 用轻量预检替代(§5.3)                |

代价: 提交阶段仍要做一次整文件 copy(见 §7.2) —— 因为 TagLib 的保存本身就是整文件重写, 这份 I/O 无法避免。

### 3.3 状态机 (按规范化的路径)

```
          save(非当前播放)                  save(当前播放)
  Clean ────────────────────▶ Clean      Clean ──────────────▶ Pending(delta)
    ▲                                                              │
    │                                                              │ save(同路径)
    │                                                              ▼
    │                                                       Pending(delta)
    │                                                       (逐键合并, 无文件)
    │                                                              │
    └─── commit: copy → 应用 delta → rename ◀──────────────────────┘
                                                                   │ 异常退出
                                                                   ▼
                                 启动: 丢弃 delta + 清扫残留 staging + 重同步 → Clean
```

## 4. 数据模型

### 4.1 `PendingEdit`

pending **只保存语义化的 delta**, 不持有任何文件:

```cpp
struct PendingEdit
{
    QString        path;   // 规范化后的原文件路径(唯一键)
    QMap<QString, QStringList> delta;  // 累积修改: key → values (空 list = 删除该键)
    qint64         base_size;   // 首次保存时原文件的 size
    qint64         base_mtime;  // 首次保存时原文件的 mtime(秒)
    QDateTime      created_at;
    WriteOrigin    origin;      // 属性面板 / 歌词面板 / 批量
};
```

字段语义:

- `delta`: 与 `TagEditWidget` 现有提交语义一致(它提交当前全部键 + 被删除键的空 value list), 逐键 last-write-wins 即可合并多次保存。
- `base_size` / `base_mtime`: 只用于**提交时检测外部改动**(§7.3), 不参与任何写入。
- 无 `temp_path`: staging 文件只在 commit 期间存在, 名字由 `path` 推导(§6)。

**delta 承担的职责:**

1. **外部改动不丢**: commit 时对比原文件当前 `size/mtime` 与 `base_*`, 若已变化, 则以**提交时刻的原文件**为基底重放 `delta`, 而不是用旧快照覆盖。
2. **累积编辑**: 同一路径的第二次保存只合并 delta; 属性面板与歌词面板各自只写自己的键, 互不覆盖。
3. **回滚可行**: 提交失败/需要撤销时, 有完整信息把内存与数据库恢复成文件真实状态。

### 4.2 journal 持久化

- 位置: `QStandardPaths::AppDataLocation` 下的 `pending_writes.json`(与播放列表缓存同目录)。
- 内容: `PendingEdit` 数组。
- 读写时机: 每次进入/离开 `Pending` 状态; 进程启动时读取一次(见 §9)。
- **与设备无关**: journal 只是几 KB 文本, 放在哪个文件系统都可以(与 staging 不同)。

## 5. 写入路径判定

### 5.1 "是否当前播放"的判定

不能用 `PlayingState` 判断: `PlayerEngine::stop()` 之后解码器仍未释放(见 §1.2)。判定依据必须是**是否真的持有该文件的句柄**:

```cpp
// core/player/player_engine.h (新增)
[[nodiscard]] bool holds_file(const QString& normalized_path) const;
// decoder_ != nullptr && decoder_->filepath() == normalized_path
```

### 5.2 判定表

| 场景                                                 | 处理路径                                                                                              |
| ---------------------------------------------------- | ----------------------------------------------------------------------------------------------------- |
| 没有任何句柄持有该路径                               | **直接提交**: 预检 → copy → 应用 delta → 原子替换(§7)                                                 |
| 当前播放 / 已加载但暂停 / 已 `stop()` 但解码器未释放 | **记录 delta**(`Pending`) 并立即尝试 commit; POSIX 成功即结束(解码器读旧 inode), 失败则等安全点(§7.1) |
| 该路径已处于 `Pending`                               | 合并 `delta`, 再按上一行处理                                                                          |
| 该路径正被库扫描 / 标签解析读取                      | 由路径级读写锁互斥(§10.4); 拿不到锁则报错"正在扫描, 稍后重试", 不排队阻塞                             |

### 5.3 首次保存的轻量预检

在不产生任何文件的前提下判断"这次提交能不能成功"(替代"建副本即验证"的做法):

| 检查                           | 手段                                                                           |
| ------------------------------ | ------------------------------------------------------------------------------ |
| 原文件存在且可读               | `QFileInfo::exists()` / `isReadable()`                                         |
| 目标目录可写(需要创建 staging) | 目录 `W_OK`, 且能创建 0 字节临时文件(立即删除)                                 |
| 空间足够                       | `QStorageInfo::bytesAvailable >= size + 余量`(staging 是同设备新文件, 只需 1×) |
| 文件未被独占(仅 Windows)       | 以 `FILE_SHARE_READ/WRITE` 打开探测                                            |

预检失败 → 立即报错, **不进入 `Pending`**, 避免用户误以为已保存。

### 5.4 顺带修正 `stop()` 语义

建议把 `PlayerEngine::stop()` 改为**真释放**: `abort → join → decoder_.reset()`。

- `Player` 已保留 `loaded_track_path_`, 重播时 `set_url()` 会重新打开, 行为不变;
- 使"停止"成为合法的 commit 时点(§7), 不必等到切歌;
- 消除"逻辑停止但仍占用文件"这一最糟糕的中间态。

## 6. 提交窗口的 staging 文件

staging 文件**只在 commit 期间存在**(正常为毫秒级), 生命周期见 §7.2。

| 项目        | 规定                                                                                                                                |
| ----------- | ----------------------------------------------------------------------------------------------------------------------------------- |
| 位置        | **与原文件同目录**(必须同设备, `rename` 才是原子的); 用 `st_dev` 校验                                                               |
| 命名        | `.<basename>.wusic-edit.<ext>`, 例: `.07 Bouncing Girl.wusic-edit.flac`                                                             |
| 扩展名      | **必须保留原扩展名**, 供 TagLib 判定容器类型                                                                                        |
| 可见性      | 名字以 `.` 开头且含 `.wusic-edit.`, 用户可辨识、便于统一过滤                                                                        |
| 生命周期    | 创建 → 写入 → `fsync` → `rename` 覆盖原文件 → 名字消失                                                                              |
| 扫描排除    | `is_audio_file()` 与 `LibraryScanner::collect_audio_files()` 统一跳过含 `.wusic-edit.` 的条目; **不能**靠内容校验排除(它是合法音频) |
| 清理        | 启动时按**名字模式**清扫监视目录直接子目录中的残留(不依赖 journal)                                                                  |
| 进阶(Linux) | `O_TMPFILE` + `linkat(AT_EMPTY_PATH)`: rename 之前连名字都不存在                                                                    |

### 6.1 为什么不用系统临时目录(`/tmp`、`%TEMP%`)

| 问题             | 说明                                                                                                                                      |
| ---------------- | ----------------------------------------------------------------------------------------------------------------------------------------- |
| **原子性**       | `/tmp` 通常是独立挂载点或 tmpfs → `rename` 跨设备 `EXDEV`, 只能"写回原文件"(open + truncate + copy), 正是会损坏原文件的做法, 方案核心失效 |
| **内存**         | tmpfs 上的大文件占用 RAM, 且受 `size=`(默认 50% RAM)限制                                                                                  |
| **Windows**      | `%TEMP%` 在 C:, 音乐库常在 D:/网络盘 → `MoveFileEx` 跨卷失败 → `CopyFile + DeleteFile` 非原子                                             |
| **权限/上下文**  | `/tmp` 文件带 `tmp_t` 之类上下文与非目标目录默认 ACL; 移入音乐目录需重建 owner/ACL/xattr/SELinux label                                    |
| **清理不可预期** | Windows 只有存储感知/磁盘清理才动 `%TEMP%`; Linux 由 systemd-tmpfiles 周期清理, **可能删掉尚未提交的 staging**                            |
| **没有解决痛点** | 强制退出后的垃圾只是从音乐目录挪到 `/tmp`; 确定性收尾仍必须靠"启动清扫"                                                                   |

## 7. 提交 (commit) 策略

### 7.1 平台策略

| 平台 / 文件系统                                  | commit 时机                                                        | 说明                                                                      |
| ------------------------------------------------ | ------------------------------------------------------------------ | ------------------------------------------------------------------------- |
| POSIX 且 `rename` 可覆盖已打开文件               | **保存后立即 commit**(staging 存活 ≈ 毫秒级)                       | `rename` 对已打开 fd 透明: 解码器继续读旧 inode, 播放零中断, 崩溃窗口最小 |
| Windows(句柄共享冲突) / fuseblk 等 `rename` 失败 | 保留 delta, 推到**安全点**: 切歌、停止、退出, 或用户显式"立即应用" | 此时才需要 §8 的"释放 → 替换 → 重载"                                      |
| 空间不足(1× 文件大小)                            | 预检即失败; 也可退化为安全点 quiesce + 原地写(§8)                  | 用 `QStorageInfo::bytesAvailable` 预检(§5.3)                              |

**无论采用哪种时机, "切歌时 flush 所有 Pending" 始终保留, 作为兜底检查点。**

### 7.2 commit 流程

```
1. 预检(§5.3) + 取写锁(§10.4)
2. 校验: 原文件仍存在; 比较当前 size/mtime 与 base_*
3. copy(原文件 → 同目录 .<name>.wusic-edit.<ext>)        // staging 从此存在
   TagLib 在 staging 上应用 delta
   (若原文件已变 → 直接以当前原文件为基底应用 delta, 外部改动自然保留)
4. fsync(staging)
5. rename(staging → 原文件)      // 原子替换; 解码器继续读旧 inode
6. fsync(父目录)                 // 保证 rename 落盘
7. 删除 journal 条目; 清内存中的 PendingEdit
8. LibraryManager::on_file_rewritten(path)   // 就地更新 size/mtime, TrackId 不变
9. 提交不改动任何元数据 ⇒ 不需要再刷新视图(见 §11.4)
```

### 7.3 冲突与失败

| 情况                                     | 处理                                                                         |
| ---------------------------------------- | ---------------------------------------------------------------------------- |
| 原文件被外部删除/移动                    | 不自动重建: 删除 staging, 保留 journal, 提示"原文件已不存在, 修改未写入"     |
| 应用 delta 失败(TagLib 报错)             | 删除 staging, 保留 journal, 报错, 下一个安全点重试                           |
| `rename` 失败(EACCES/EXDEV/EBUSY)        | 删除 staging, 保留 journal, 退化为 §8 路径或下一个安全点重试                 |
| 进程在 rename 之前崩溃                   | 残留一个 staging(名字可识别), 启动清扫(§9.2); 原文件完好                     |
| 进程在 rename 之后、journal 清理之前崩溃 | rename 已生效: 启动时 journal 仍有该路径 → 只做状态重同步, 不触碰原文件      |
| 写后文件不可解析                         | 写前探测(ffmpeg `avformat_open_input`); 失败则不 rename, 删除 staging 并报错 |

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
2. 单个失败: 保留 journal(可能残留一个 staging), 退出前以非阻塞方式提示"以下文件的标签未能写入: …"。
3. 超时: 同失败处理(不阻塞用户退出)。

### 9.2 异常退出后的启动流程

```
读取 pending_writes.json
  ├─ 每条记录: 丢弃 delta(异常退出即丢弃, 符合用户预期)
  └─ 逐条处理:
       1) LibraryManager 重解析原文件 → 覆盖该路径在库数据库中的元数据
       2) 播放列表缓存(*.wcpl)按文件真实元数据修正受影响的条目
       3) 清空 journal
另: 清扫监视目录直接子目录里的 .wusic-edit.* 残留(按名字模式, 不依赖 journal)
```

> pending 期间**没有文件需要删除**; 只有崩溃恰好落在 commit 的毫秒级窗口时才会残留一个 staging, 由最后一步按名字清扫。

### 9.3 与不变式的关系

- **I1 / I4 / I5**: 未提交期间不产生文件; 异常退出只丢弃 delta, 原文件从未被触碰。
- **I2**: 因为采用"Pending 期间即时更新数据库"的策略(§10.1, 决策 D2), 崩溃后必须按文件重同步, 这正是 9.2 步骤 1–2 的职责。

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

- staging 文件对扫描器不可见(§6); pending 期间本来就不存在文件。
- 非当前播放的写入若采用原地写(空间不足的退化路径), 必须与扫描器读取互斥。

### 10.4 路径级读写锁

新增轻量 `MediaFileLockRegistry`:

```cpp
bool try_lock_write(const QString& path);   // 写入者
class ReadGuard;                            // 扫描器 / 标签解析
```

- 扫描器在解析单个文件期间持读锁; 写入者持写锁。
- 写入者在拿不到写锁时(扫描进行中)选择: 短暂等待(≤200 ms)或退化为 `Pending`(只记 delta), 不阻塞 UI。

## 11. 元数据刷新的分档策略

### 11.1 判据不是"歌词 vs 其他"

`lyrics` 本身就是 DSL 的合法属性(`DSL.md` 的属性表包含 `lyrics`), 因此**歌词也可能参与排序/分组**。正确判据是:

> **改动字段集合 ∩ 当前布局依赖字段集合 = ∅ ⇒ 不重建**

### 11.2 三类刷新

| 条件                                                   | 动作                                                          |
| ------------------------------------------------------ | ------------------------------------------------------------- |
| 命中排序 / 分组 / bucket / DSL 表达式使用的字段        | `rebuild_async()`(唯一会改变行序与分组的动作)                 |
| 仅命中当前显示的列                                     | 精确 `emit dataChanged(row, row)`(用 `find_track_index` 定位) |
| 两者都不命中(典型: 只改歌词且歌词未参与布局、也不是列) | **不动视图**                                                  |

### 11.3 依赖字段的收集

- `PlaylistLayoutBuilder` 新增 `dependent_types()`: 遍历 sort 规则、group 规则、bucket 条件与 DSL AST 中出现的字段, 收集为 `QSet<SortType>`。
- 视图模型新增 `displayed_types()`: 由 `columns_` 得出。
- 由 delta 反查 `SortType`: 复用 `gMapStrToSorttype`; `LYRICS` 等不在 `SortType` 中的键视为"仅存储"。
- 媒体库侧(`LibraryBrowseModel`)同理: 分组依赖 `artist/album/genre/folder/year` 与 DSL 字段, 命中 → `refresh()`, 否则仅 `dataChanged` 或不动。

### 11.4 与未提交修改(delta)的关系(正交)

- 布局刷新只看**内存元数据**, 与"磁盘上是否有未提交修改 / staging"无关。
- commit 只处理**字节**, 不改变任何元数据, 因此 **commit 之后不需要再刷新视图**。
- 唯一联动: commit 失败或需要回滚时, 用 delta 的逆操作 + 原始 meta 快照恢复, 然后做一次完整刷新。

### 11.5 附带收益

修复现状问题: 保存任意标签都会触发整表重建 → 列表跳顶、滚动位置与展开状态丢失。改造后只有真正影响布局的字段才重建。

## 12. 各入口的改造

| 入口                              | 改造后行为                                                                                                                                 |
| --------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------ |
| 属性面板 (`TagEditWidget`)        | 只提交 delta; 不再调用 `stop()/play()/pause()/set_position()`; 当前曲目走 `Pending(delta)` + 提交窗口 ⇒ 编辑当前播放曲目的标签**完全无感** |
| 歌词面板「保存到标签」            | 保留"无默认保存, 全部手动指定"的交互; 但写入改为走统一写入者(不再 UI 线程同步写)                                                           |
| 歌词面板「保存到源文件 / 另存为」 | 不变(写 `.lrc` sidecar, 不涉及音频文件)                                                                                                    |
| 未来: 库浏览批量编辑、拖拽歌词    | 复用同一入口                                                                                                                               |

## 13. 接口与职责

### 13.1 职责划分

| 层                               | 职责                                                                               |
| -------------------------------- | ---------------------------------------------------------------------------------- |
| `service/tag_writeback_service`  | **唯一写入口**: 判定路径、维护 delta/journal、调度 staging 与 commit、驱动状态收敛 |
| `service/pending_tag_store` (新) | journal 持久化与查询(可内嵌于上者)                                                 |
| `core/player`                    | 只读文件持有者: `holds_file` / `quiesce_file` / `reload_at`                        |
| `core/utils/audio`               | 无状态 TagLib 读写 + staging 辅助(创建/命名/应用 delta/清扫)                       |
| `model/library`                  | `on_file_rewritten(path)`; metadata 更新 API                                       |
| `model/playlist`                 | 按路径更新条目元数据; 分档刷新                                                     |
| `view`                           | 只发请求、只收信号                                                                 |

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
    void submit(TagWriteRequest request);          // 异步: 预检 → 记录 delta → 立即或安全点 commit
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
Writer    : 预检 → holds_file(path) == true → 记录 delta(Pending)
          : copy(path → .x.wusic-edit.flac)          (worker, 毫秒级)
          : TagLib 在 staging 上应用 delta → fsync
          : emit sgn_meta_updated(...)               ← 用户立刻看到新歌词
          : rename(staging → path) + fsync(dir)      ← 解码器仍读旧 inode, 播放无感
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
Writer    : 预检 → 记录 delta(Pending); 立即 commit 失败(共享冲突)
切歌/停止/退出 (安全点)
          : PlayerEngine::quiesce_file(path)      (join + 关文件)
          : copy → 应用 delta → rename(或原地写)
          : PlayerEngine::reload_at(path, pos, resume)   (设备不重启)
          : on_file_rewritten(path), journal 清空
```

### 14.4 异常退出恢复

```
启动: 读 journal
  → 丢弃 delta(没有文件需要删除)
  → 清扫 .wusic-edit.* 残留(名字模式)
  → 对每个 path: 重解析原文件 → 覆盖库数据库行 → 修正播放列表缓存
  → 清空 journal
```

## 15. 失败模式与降级矩阵

| 失败点                              | 影响                     | 降级/恢复                                      |
| ----------------------------------- | ------------------------ | ---------------------------------------------- |
| 预检失败(空间/权限/只读)            | 不进入 Pending           | 立即报错, 用户明确知道未保存                   |
| staging 创建失败                    | 无法提交                 | 删除残留, 保留 journal, 报错; 下一个安全点重试 |
| 应用 delta 失败                     | staging 不可用           | 删除 staging, 保留 journal, 报错               |
| 磁盘满(commit 阶段)                 | `rename` 失败            | 保留 journal, 安全点重试                       |
| `rename` 不支持(EACCES/EXDEV/EBUSY) | 无法原子替换             | 退化到 §8 路径(需要时释放解码器)               |
| 原文件被外部修改                    | 直接 rename 会丢外部改动 | 以当前原文件为基底重放 delta                   |
| 原文件被外部删除                    | 无目标可替换             | 删除 staging, 保留 journal 并提示              |
| 写后文件不可解析                    | 可能损坏原文件           | 写前探测; 失败则不 rename, 删除 staging 并报错 |
| 退出时 flush 超时                   | 修改未落盘               | 保留 journal + staging, 提示涉及的文件         |
| 崩溃于 rename 与 journal 清理之间   | journal 残留             | 启动时该路径仍在 journal → 仅做状态重同步      |
| 崩溃于 commit 窗口                  | 残留一个 staging         | 启动按名字清扫; 原文件完好                     |

## 16. 测试计划

### 16.1 单元/集成测试 (Catch2, 纳入 `test/`)

| 用例                         | 断言                                                                                               |
| ---------------------------- | -------------------------------------------------------------------------------------------------- |
| 非当前播放写入               | 原路径内容更新; `TrackId` 不变; 无 staging 残留; journal 清空                                      |
| 当前播放写入                 | 原文件 `size/mtime` 不变(写入前快照); pending 期间目录内**没有**额外文件; 播放线程无重建(计数为 0) |
| 连续两次写入同一路径         | journal 中只有一条记录; delta 正确合并(逐键 last-write-wins)                                       |
| commit(POSIX 立即)           | staging 消失; 内容 = 期望; 已持有的读句柄仍能完整读到旧内容                                        |
| commit 时原文件被外部修改    | 外部改动保留 + delta 生效                                                                          |
| 模拟崩溃(不 commit 直接退出) | 无文件残留; DB/缓存收敛到文件真实值                                                                |
| 模拟崩溃于 commit 窗口       | 残留的 `.wusic-edit.*` 在下次启动被清扫                                                            |
| 只改歌词                     | 视图 `modelReset` 计数 = 0, `dataChanged` 计数 = 0                                                 |
| 改 artist(参与分组)          | `modelReset` 计数 = 1, 行序正确                                                                    |
| 空间不足 / 只读文件          | 预检阶段失败; 原文件字节不变(校验哈希)                                                             |
| 扫描器可见性                 | `.wusic-edit.*` 永不进入库索引与拖拽源(见 [库扫描内容校验](library_scan_validation.md))            |

### 16.2 手工验证

- 真实播放中保存歌词: 无爆音、无位置跳变、FFmpeg 无错误日志(可作为回归指标统计)。
- `/mnt/win_c`(fuseblk) 与普通 ext4 各验证一次 rename/退化路径。
- Windows 下验证"切歌时提交"。

## 17. 分期落地

| 阶段              | 内容                                                                                                                                          | 验收标准                                                          |
| ----------------- | --------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------- |
| **1. 统一写入者** | `TagWritebackService` 重写: `submit()` / 预检 / delta + journal; 歌词面板接入; 删除 `stop()/play()/pause()/set_position()` 拼装; 统一状态收敛 | 播放中保存歌词/标签无中断、无 FFmpeg 错误; 库与列表元数据即时正确 |
| **2. 提交与恢复** | staging + 原子替换 + delta 重放 + `on_file_rewritten` + 启动清扫/重同步 + 退出 flush                                                          | 崩溃后原文件完好、状态收敛、无残留; `TrackId` 不漂移              |
| **3. 播放层 API** | `holds_file` / `quiesce_file` / `reload_at`; `stop()` 改为真释放; Windows 退化路径                                                            | Windows/fuseblk 下切歌提交无异常                                  |
| **4. 分档刷新**   | `dependent_types()` + `on_meta_updated()`(播放列表/媒体库)                                                                                    | 只改歌词不重建; 改布局字段恰好重建一次; 滚动位置保持              |

## 18. 决策记录

| 编号 | 决策                                                                       | 理由                                                                                            |
| ---- | -------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------- |
| D1   | POSIX 下**保存后立即 commit**, Windows/失败退化到安全点                    | `rename` 对已打开 fd 透明 ⇒ 零中断、pending 窗口最小、崩溃丢失最少                              |
| D2   | Pending 期间**即时更新库数据库/缓存**, 崩溃后按文件重同步                  | 用户立刻看到新元数据, 库搜索也能命中; journal 提供精确回滚范围                                  |
| D3   | 所有写入**统一使用原子替换**(copy → 应用 delta → rename), 空间不足才原地写 | 一套代码覆盖两条路径; 避免 TagLib 原地写失败导致文件损坏                                        |
| D4   | `PlayerEngine::stop()` 改为**真释放**(abort → join → reset)                | 消除"逻辑停止但仍占用文件"的中间态, 使"停止"成为合法提交点                                      |
| D5   | journal **存语义化 delta**                                                 | 支持外部改动后的重放、累积编辑与回滚                                                            |
| D6   | 歌词面板保留"无默认保存、全部手动指定"                                     | 用户偏好歌词写入文件; 不引入"播放中默认写 sidecar"的隐式行为                                    |
| D7   | 视图刷新按"**改动字段 ∩ 布局依赖字段**"分档                                | 修正"歌词 vs 其他"的错误切分(歌词可参与 DSL 布局), 同时修复跳顶问题                             |
| D8   | **pending 只存 delta, 不保留整文件副本**; staging 只在 commit 窗口存在     | pending 期间零磁盘占用、零目录污染; 不依赖"只有一个副本"的前提; 异常退出无需删文件              |
| D9   | staging **必须与目标同设备**, 禁止系统临时目录(`/tmp`、`%TEMP%`)           | 原子替换要求同设备 `rename`; 系统 tmp 还带来 tmpfs 内存、跨卷、安全上下文、清理时机不可控等问题 |

> 关联: 扫描侧的内容校验(与 staging 排除相关)见 [library_scan_validation.md](library_scan_validation.md)。

## 19. 风险与限制

- **硬链接**: `rename` 会断开硬链接(指向旧 inode 的另一个名字仍是旧内容)。可在提交前检测 `st_nlink > 1` 并退化到原地写。
- **瞬时空间**: 原子替换需要 1× 文件大小的额外空间(staging)。大文件(> 1 GB)预检空间不足时退化到原地写或直接报错。
- **目标目录不可写**: 无法创建 staging(例如文件可写但目录只读)。此时只能原地写(需 quiesce)或报错。
- **网络/特殊文件系统**: `rename` 原子性、`fsync` 语义取决于挂载方式; fuseblk 对打开中的文件 rename 可能失败 → 走退化路径。
- **多实例**: 两个 WusicPlayer 同时编辑同一文件, journal 互相不可见; 本期通过 commit 时的 `base_*` 校验降低风险, 但不提供跨进程锁。
- **外部程序**: 其他播放器若在提交窗口内读取该文件, 原子替换对它们同样安全(读到旧或新, 不会读到半写)。
- **杀毒/索引服务**: Windows 上可能短暂占用目标文件, 使 rename 失败 → 安全点重试。

## 20. 附录: 涉及的代码位置

| 位置                                                                                           | 现状职责                            | 改造方向                                                          |
| ---------------------------------------------------------------------------------------------- | ----------------------------------- | ----------------------------------------------------------------- |
| [service/tag_writeback_service.cpp](../../src/service/tag_writeback_service.cpp)               | 属性面板保存编排(含 stop/play 拼装) | 重写为唯一写入口 + delta/journal + commit 调度                    |
| [service/tag_writeback_service.h](../../src/service/tag_writeback_service.h)                   | 服务声明                            | 新增 `submit()` / `flush_all()` / 信号                            |
| [core/utils/audio.cpp](../../src/core/utils/audio.cpp)                                         | `taglib_writeback()`(原地保存)      | 提取"在指定路径上应用 delta"的原语 + staging 辅助(创建/命名/清扫) |
| [core/player/decoder.cpp](../../src/core/player/decoder.cpp)                                   | 持有 `AVFormatContext`              | 暴露 `filepath()`, 供 `holds_file()` 使用                         |
| [core/player/player_engine.cpp](../../src/core/player/player_engine.cpp)                       | `stop()` 不释放 / `set_url()` 重建  | 新增 `holds_file` / `quiesce_file` / `reload_at`; `stop()` 真释放 |
| [core/player/device.cpp](../../src/core/player/device.cpp)                                     | `pause()` = `ma_device_stop()`      | 退化路径不再停设备                                                |
| [view/tag_edit_widget/tag_edit_widget.cpp](../../src/view/tag_edit_widget/tag_edit_widget.cpp) | 提交完整期望状态                    | 保持提交语义, 经服务写入                                          |
| [view/side_panel/side_panel.cpp](../../src/view/side_panel/side_panel.cpp)                     | UI 线程同步写歌词标签               | 改为 `submit()`, 并接收 `sgn_meta_updated` 刷新侧栏               |
| [model/playlist/playlist_layout.cpp](../../src/model/playlist/playlist_layout.cpp)             | 布局构建                            | 新增 `dependent_types()`                                          |
| [model/library/library_scanner.cpp](../../src/model/library/library_scanner.cpp)               | 按扩展名收集文件                    | 增加 `.wusic-edit.` 名字过滤 + 读锁 + 内容校验(见扫描设计文档)    |
| [model/library/library_manager.cpp](../../src/model/library/library_manager.cpp)               | 扫描/对账                           | 新增 `on_file_rewritten()` + watcher 自我事件抑制                 |

