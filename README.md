# WusicPlayer

<p align="center">
  <img alt="Platform" src="https://img.shields.io/badge/platform-Linux-2ea44f">
  <img alt="Platform" src="https://img.shields.io/badge/platform-Windows-2ea44f">
  <img alt="Language" src="https://img.shields.io/badge/language-C%2B%2B26-00599C">
  <img alt="Qt" src="https://img.shields.io/badge/Qt-6.5+-41CD52">
  <img alt="Build" src="https://img.shields.io/badge/build-CMake-064F8C">
  <img alt="License" src="https://img.shields.io/badge/license-GPLv3-blue">
  <img alt="Status" src="https://img.shields.io/badge/status-WIP-orange">
</p>

---

> [!WARNING]
> WusicPlayer 当前仍处于开发阶段，稳定性和兼容性不作保证。

---

## 简介

WusicPlayer 是一个个人 Qt 项目，有两个目标：

1. 构建一个适用于 Linux 桌面工作流的实用、现代本地音乐播放器。
2. 在 Linux 端提供受 **Foobar2000 + foobox (v6) 主题** 启发的交互体验（不追求重量级的专业音频功能）。

项目采用模块化的分层架构，使用 FFmpeg 解码 + miniaudio 播放后端、TagLib 标签读写、SQLite FTS5 音乐库搜索。

## 功能特性

### 播放
- 本地音频播放（FFmpeg 解码 + miniaudio 输出）
- 播放 / 暂停 / 停止 / 上一首 / 下一首 / 进度跳转 / 音量 / 静音
- 播放模式：顺序、随机、单曲循环、列表循环
- 音频输出设备切换
- 十段均衡器（自定义预设）

### 播放列表
- 创建、重命名（内联编辑）、复制、删除、保存
- 导入文件 / 文件夹（可配置"未入库文件"的添加策略）
- 多列表格视图，支持列排序、自定义列
- 灵活的排序表达式（如 `%artist% %album% | %track_number%`）
- 列表内拖动排序

### 音乐库
- 基于目录的音乐库扫描与增量更新（文件监控 + 定时 reconcile）
- 媒体库浏览：按艺术家 / 专辑 / 流派 / 文件夹 / 年份分组
- 元数据展示与编辑（写入文件）
- 封面显示

### 搜索
- **媒体库搜索**：SQLite FTS5，支持前缀匹配与子串匹配（CJK 友好）
- **播放列表内搜索**：内存索引，实时过滤
- 搜索结果直接播放，并同步定位到主界面

### 歌词
- 同步歌词（内嵌 / 外部 LRC）
- 桌面歌词悬浮窗
- 网络歌词搜索（网易云音乐源）
- 内置歌词 / 标签编辑器

### 界面与自定义
- 主题系统：系统主题、内置主题（深 / 浅）、外部插件主题
- 基于 QStyle 的自定义渲染（不使用 QSS）
- 可配置快捷键
- 自定义图标

### 数据
- `WusicPlayer.json` 配置持久化
- 标签元数据写回音频文件
- 启动时恢复播放状态

## 截图

| 主窗口                                           | 均衡器                         |
| ------------------------------------------------ | ------------------------------ |
| ![Main Window](docs/screenshots/main_window.png) | ![EQ](docs/screenshots/eq.png) |

更多截图见 [`docs/screenshots/`](docs/screenshots/)。

## 快速开始（Linux）

```bash
# 1. 安装依赖
sudo apt install qt6-base-dev qt6-multimedia-dev qt6-svg-dev qt6-sql-dev \
    libavcodec-dev libavformat-dev libavutil-dev libavfilter-dev \
    libtag1-dev libssl-dev zlib1g-dev libuchardet-dev ninja-build pkgconf git

# 2. 克隆仓库（含子模块）
git clone --recurse-submodules <repository-url>
cd WusicPlayer

# 3. 配置并构建
cmake --preset debug
cmake --build --preset debug

# 4. 运行
./build/debug/src/WusicPlayer
```

更详细的构建说明（含 Windows / macOS）见 [`docs/BUILDING.md`](docs/BUILDING.md)。

## 测试

```bash
cmake --preset debug          # 首次会同时构建 Catch2 submodule
cd build/debug && ctest
```

单元测试使用 [Catch2 v3](https://github.com/catchorg/Catch2)（git submodule，位于 `thirdparty/Catch2`）。
测试目录/文件名与所测源文件一一对应（例如 `test/dsl/parser.cpp` ↔ `src/core/dsl/parser.h`），
每个测试文件编译为独立可执行文件并注册到 CTest：

| 模块     | 可执行文件                                                                                                       |
| -------- | ---------------------------------------------------------------------------------------------------------------- |
| dsl      | `test_dsl_lexer`、`test_dsl_parser`、`test_dsl_registry`、`test_dsl_evaluator`、`test_dsl_integration`           |
| library  | `test_library`、`test_library_repo`、`test_library_scanner`、`test_library_manager`、`test_library_browse_model` |
| playlist | `test_playlist`、`test_playlist_repo`、`test_playlist_manager`、`test_playlist_view_model`                       |
| 播放队列 | `test_playback_queue_service`                                                                                    |
| 搜索     | `test_library_search_backend`                                                                                    |
| 歌词     | `test_lrc_parser`                                                                                                |
| 工具     | `test_utils_path`、`test_utils_audio`                                                                            |

单独运行某个模块 / 用例（Catch2 过滤器）：

```bash
./build/debug/test/test_library_manager                 # 整个模块
./build/debug/test/test_library_manager "[library]"     # 按 tag
./build/debug/test/test_library_manager --list-tests    # 列出用例
```

## 文档

| 文档                                             | 说明                                             |
| ------------------------------------------------ | ------------------------------------------------ |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)   | 架构设计：分层、模块、关键机制、命名约定         |
| [`docs/USAGE.md`](docs/USAGE.md)                 | 使用指南：界面布局、右键菜单、拖拽、搜索、快捷键 |
| [`docs/BUILDING.md`](docs/BUILDING.md)           | 各平台构建说明                                   |
| [`docs/THEME_SYSTEM.md`](docs/THEME_SYSTEM.md)   | 主题系统（含外部插件编写）                       |
| [`docs/AUDIO_BACKEND.md`](docs/AUDIO_BACKEND.md) | 音频后端：播放链路、EQ 与插件化                  |
| [`docs/DSL.md`](docs/DSL.md)                     | 排序/分组 DSL 参考：语法、属性、原语             |
| [`docs/i18n.md`](docs/i18n.md)                   | 翻译流程说明                                     |
| [`docs/design/`](docs/design/)                   | 模块级设计文档                                   |

## 待办事项

- [ ] 音频频谱可视化
- [ ] 智能播放列表（保存的查询）
- [ ] 扩展单元测试覆盖率
- [ ] 分发打包（AppImage / Flatpak / .deb）

## 许可证

本项目使用 **GPLv3** 许可证。详见 [LICENSE](LICENSE)。

## 致谢

- [Foobar2000](https://www.foobar2000.org/) / [foobox](https://github.com/dream7180/foobox-en) - UI 灵感
- [FFmpeg](https://ffmpeg.org/) - 音频解码
- [miniaudio](https://miniaud.io/) - 音频输出
- [TagLib](https://taglib.org/) - 元数据处理
- [magic_enum](https://github.com/Neargye/magic_enum) - C++ 枚举反射
- [Qt](https://www.qt.io/) - 应用框架
- [qt-solutions](https://github.com/qtproject/qt-solutions/) - Qt 拓展功能合集