# 音频后端 (播放链路与 EQ)

> **状态**: 已实现 · 本文描述**当前**结构与取舍; 具体类型/函数以代码为准
>
> **相关文档**: [架构设计](ARCHITECTURE.md) · [快捷键系统](design/shortcut_architecture.md) · [使用说明](USAGE.md)

## 1. 结构

```
应用层    EQWidget ─ IEqPlugin (插件 UI)
             │ apply / instant / restore
             ▼
          PlaybackController ── EqConfig(任意 band)
             │
播放层       ▼
          Player(QObject 门面) -> PlayerEngine(状态机/线程协调)
             │ set_url()
             ▼
          Decoder(FFmpeg 解码 + EQ filter graph, 独立工作线程)
             │ F32StereoFrame 帧流
             ▼
          SPSCRingBuffer(无锁环形缓冲, 满时阻塞)
             ▲
          Device(miniaudio 回调拉取)
```

各层职责:

- **`PlaybackController`** —— 门面: 播放控制、音量、EQ 配置; 持久化 `playback` 段; 缓存当前 `EqConfig`。
- **`Player`** —— `QObject` 门面, 广播播放状态等信号, 内部持有 `PlayerEngine`。
- **`PlayerEngine`** —— 播放状态机、解码器生命周期、预填充、watchdog 线程、待应用 EQ 的缓存。
- **`Decoder`** —— FFmpeg 解码 + EQ filter graph, 单工作线程。
- **`SPSCRingBuffer`** —— 解码线程到输出线程的无锁帧缓冲。
- **`Device`** —— miniaudio 输出, 回调拉取帧。

播放器在整首播放期间**持有文件句柄**(解码器常驻)。需要写入文件的一方(标签写回)因此要显式
"释放 → 写入 → 按位置重载", 而不是依赖 `stop()` —— 详见 [标签写回](design/tag_writeback.md)。

## 2. 数据流

### 2.1 解码与输出

```
set_url → 停止旧解码器 → 新建 Decoder → 应用缓存的 EQ 配置 → 工作线程
  循环: 读 packet → 解码 frame → [EQ 启用则过 filter graph] → 写环形缓冲
  预填充约 100ms 后开始出声 (减少启动卡顿)
  停止: 置 abort 标志并暂停设备; 真正的 join/关闭发生在下次载入或显式释放
```

### 2.2 EQ 配置下发

```
EQWidget → PlaybackController::set_eq_config
         → Player → PlayerEngine (缓存 + 有解码器就转发) → Decoder
         → 解码线程按需处理(见 §3.2)
```

链路上每层都可以没有"下一个" —— 未开始播放时配置停在 `PlayerEngine` 的缓存里,
`set_url` 建好解码器后立即下发, 保证"播放前设的 EQ"对任意歌曲都生效。

## 3. EQ 设计

### 3.1 为什么是"任意 band"

`EqConfig` 只有 `enabled` 与一组 band(类型、中心频率、Q、增益), 数量不限 —— 后端的
filter graph 本来就是按 band 顺序串起来的, 没有"必须十段"的理由。
插件(`IEqPlugin`)负责把它的 UI 映射成这份配置, 内建插件给的是十段, 但不是限制。
类型定义见 `include/plugin/eq_types.h`。

### 3.2 双路径更新(为什么不是每次都重建 graph)

解码线程比较"请求的配置"和"当前生效的配置":

- **结构相同**(enabled、每个 band 的 type/freq/q 都没变) → 只对每个 band 发一次
  "改增益"命令, 不重建 graph。拖动某个滑块时这是常态, 重建会造成可听的断续。
- **结构变化或首次应用** → 重建整条 filter graph。

### 3.3 线程模型

- `m_pending_eq` —— 原子存放最新请求, 任意线程可写。
- `m_applied_eq` —— 解码线程独占, 代表当前真正生效的配置。
- `m_has_eq_changed` —— 原子标志, 通知解码线程"有新配置要看"。

配置对象一律以 `shared_ptr<const EqConfig>` 传递, 因此"换配置"不需要加锁排队,
也不会在解码线程读到半成品。

## 4. 插件化

`IEqPlugin` 的职责边界:

- 提供自己的 UI(`create_eq_widget`), 与后端参数无耦合;
- 输出/接受 `EqConfig`(`eq_config` / `restore_from_config`);
- 会话语义: `apply_current` 提交、`revert` 撤销、`reset` 复位;
- 即时模式下发 `sgn_config_changed`, 容器据此直接下发后端(不经过 Apply)。

`EQWidget` 只做容器与编排: 插件列表、应用到后端、按持久化的 `plugin_id` 恢复选中项。
后端不认识任何具体插件, 只认识 `EqConfig`。

## 5. 持久化

`PlaybackController` 在 `WusicPlayer.json` 的 `playback` 段保存 `eq`: 选中的 `plugin_id`、
启用状态与 band 列表(参数即 `EqConfig` 的字段)。启动加载后在文件加载前完成缓存,
因此恢复的配置对第一首歌同样有效。

## 6. 关键代码位置

- `src/controller/playback_controller.*` —— 门面与 EQ 配置持久化
- `src/core/player/player.*` —— `QObject` 门面
- `src/core/player/player_engine.*` —— 状态机、线程协调、待应用配置
- `src/core/player/decoder.*` —— 解码与 EQ filter graph
- `src/core/player/device.*` / `ring_buffer.hpp` —— 输出与无锁缓冲
- `include/plugin/eq_types.h` / `i_eq_plugin.h` —— 对外 EQ 类型与插件接口
- `src/core/eq/builtin/` —— 内建十段 EQ 插件
- `src/view/eq_widget/` —— EQ 窗口容器
