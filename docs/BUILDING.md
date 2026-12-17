# WusicPlayer 构建

## 要求 (所有平台)

- **Qt** ≥ 6.5
- **CMake** ≥ 3.24（GCC 使用 C++26，Clang/MSVC 使用 C++23）
- **Ninja** (推荐使用) 或 Make
- **Git** (用于获取 submodule)
- **pkg-config** (Linux / MSYS2 / Homebrew, 用于查找系统库)

### 部署源代码 (git clone & git submodule)
```bash
git clone --recurse-submodules https://github.com/your/wusicplayer.git
# 如果已经克隆仓库, 则进行更新:
git submodule update --init --recursive
```

第三方子模块位于 `thirdparty/`: `magic_enum`、`Catch2`(测试)、`qt-solutions`.

LRC 编码检测需要 `uchardet`，字符集转换需要 `iconv`（Windows/MSVC 下使用 win-iconv）。
`qt-solutions` 取其 `qtsingleapplication` 用于单实例运行；上游只有 qmake 工程，由
`cmake/dependencies/qtsingleapplication.cmake` 手工编译为静态库。

依赖获取策略：
- Linux / MSYS2 / macOS 优先使用系统安装的开发包；找不到时 CMake 会通过 FetchContent 下载 TagLib / uchardet 源码构建。
- Windows (MSVC) 不依赖 vcpkg 或系统开发包：TagLib (v2.3.2)、uchardet (0.0.8)、win-iconv (v0.0.11)
  由 `cmake/dependencies/*.cmake` 在首次配置时通过 FetchContent 自动下载构建。
  ~~fxxk vcpkg server~~
- 项目当前不再使用 OpenSSL 与 zlib；首次配置需要网络，离线构建可预先准备源码并设置
  `FETCHCONTENT_SOURCE_DIR_<NAME>`。

---

## Windows (MSVC)

### 1. 环境要求

- **Visual Studio / Build Tools**：安装“使用 C++ 的桌面开发”工作负荷和 Windows 10/11 SDK。
- **Qt** ≥ 6.5：通过 Qt Online Installer / MaintenanceTool 安装 **MSVC 2022 64-bit** 套件。
  该套件包含项目所需的 `Core`、`Widgets`、`Network`、`Svg`、`Sql`、`Test`、`LinguistTools`。
  示例路径：`C:\Qt\6.12.1\msvc2022_64`。
- **CMake** ≥ 3.24、**Ninja**、**Git**。
- 初始化子模块：
  ```powershell
  git submodule update --init --recursive
  ```
- 不需要安装 OpenSSL / zlib，也不需要 vcpkg；TagLib、uchardet、win-iconv 由 CMake FetchContent 自动获取。

### 2. 准备 FFmpeg（MSVC 预编译共享库）

从 [FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds/releases) 下载 **win64 shared** 包，
例如 `ffmpeg-n9.1-latest-win64-lgpl-shared-9.1.zip`（LGPL 版不含 x264/x265；需要 GPL 编解码器时用 `gpl-shared`）。
解压到固定目录，例如 `C:\deps\ffmpeg`，确保目录结构为：

```
C:\deps\ffmpeg\
├── include\
├── lib\      (avcodec.lib / avformat.lib / avutil.lib / avfilter.lib 等导入库)
└── bin\      (avcodec-63.dll 等运行时 DLL)
```

> 必须使用 **shared** 版本：`cmake/dependencies/ffmpeg.cmake` 只链接四个导入库；
> static 版本还需要手动链接大量传递依赖，当前 CMake 不支持。

### 3. 进入 MSVC 环境

使用 **x64 Native Tools Command Prompt for VS**，或在 PowerShell 中从 `vcvars64.bat` 注入环境变量。
注意：

- 配置期间不要把 MSYS2 的 `mingw64\bin` 留在 `PATH` 中，否则 CMake 可能找到 MSYS2 的头文件/库
  （Vulkan、TagLib、FFmpeg 等）。
- MSYS2 自带的 CMake 会把 `C:/msys64/mingw64` 当作系统前缀；建议使用 Qt 自带的 Windows 原生 CMake。
- `vcvars64.bat` 通常位于 `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\`

PowerShell 注入示例（按本机 VS 路径调整）：
```powershell
$env:PATH = [Environment]::GetEnvironmentVariable("Path","Machine") + ";" +
            [Environment]::GetEnvironmentVariable("Path","User")
$envOut = cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && set'
foreach ($line in $envOut) {
    if ($line -match '^([^=]+)=(.*)$') {
        Set-Item -Path "env:$($matches[1])" -Value $matches[2]
    }
}
$env:PATH = ($env:PATH -split ';' | Where-Object { $_ -notmatch 'msys64' }) -join ';'
```

### 4. 配置与编译

使用独立的 MSVC 构建目录（不要复用 MinGW 的 `build/debug`）：

```powershell
& "C:\Qt\Tools\CMake_64\bin\cmake.exe" -S . -B build/msvc-release -G Ninja `
  -DCMAKE_MAKE_PROGRAM="C:/Qt/Tools/Ninja/ninja.exe" `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="C:/Qt/6.12.1/msvc2022_64" `
  -DFFMPEG_ROOT="C:/deps/ffmpeg" `
  -DWUSIC_BUILD_TESTS=ON

& "C:\Qt\Tools\CMake_64\bin\cmake.exe" --build build/msvc-release
```

说明：
- 首次配置会从 GitHub / Debian 镜像下载 TagLib（含 utfcpp 子模块）、uchardet、win-iconv 源码；
  之后可加 `-DFETCHCONTENT_UPDATES_DISCONNECTED=ON` 避免检查更新。
- MSVC 下 CMake 尚不支持 `CXX_STANDARD 26` 方言映射，项目自动改用 C++23（代码未使用 C++26 反射）。
- 若要构建 Debug 配置，使用 `-B build/msvc-debug -DCMAKE_BUILD_TYPE=Debug`，其余参数相同。

### 5. 运行测试

```powershell
$env:PATH = "C:\Qt\6.12.1\msvc2022_64\bin;C:\deps\ffmpeg\bin;" + $env:PATH
& "C:\Qt\Tools\CMake_64\bin\ctest.exe" --test-dir build/msvc-release -R "^test_" --output-on-failure
```

已知 Windows 下失败的用例（测试基于 POSIX 假设，与依赖无关）：
- `test_utils_lyrics`：期望 `/music/...` 绝对路径，Windows 下会带盘符
- `test_utils_media_file`：依赖“文件已打开时仍可 rename”的 POSIX 语义

### 6. 部署与运行

项目提供 `script/bundle-msvc.ps1`，会自动从 `CMakeCache.txt` 读取配置阶段使用的 Qt / FFmpeg 路径：

```powershell
pwsh -ExecutionPolicy Bypass -File .\script\bundle-msvc.ps1 -Config Release

# 可选：同时生成 build\WusicPlayer-msvc-release.zip
pwsh -ExecutionPolicy Bypass -File .\script\bundle-msvc.ps1 -Config Release -Zip

# 查看完整参数说明
pwsh -ExecutionPolicy Bypass -File .\script\bundle-msvc.ps1 -Help
```

脚本会完成以下工作并输出到 `build\bundle-msvc-release\`：
1. 复制 `WusicPlayer.exe`
2. 调用 `windeployqt --release --no-translations --no-ffmpeg --compiler-runtime` 部署 Qt DLL 与插件
3. 复制 `FFMPEG_ROOT\bin\*.dll`
4. 复制项目翻译 `translations\wusicplayer_zh_CN.qm`

输出目录内容示例：
```
build\bundle-msvc-release\
├── WusicPlayer.exe
├── Qt6Core.dll / Qt6Gui.dll / Qt6Widgets.dll / Qt6Network.dll / Qt6Sql.dll / Qt6Svg.dll
├── avcodec-63.dll / avformat-63.dll / avutil-61.dll / avfilter-12.dll / ...
├── platforms\ / sqldrivers\ / imageformats\ / styles\ / tls\ / ...
├── translations\wusicplayer_zh_CN.qm
└── vc_redist.x64.exe
```

直接运行 `build\bundle-msvc-release\WusicPlayer.exe` 即可。目标机器若缺少 VC 运行库，
先运行目录中的 `vc_redist.x64.exe`。

> `--no-ffmpeg` 用于避免 windeployqt 部署 Qt 自带的 FFmpeg DLL 与项目使用的 BtbN FFmpeg 9.x 冲突；
> `--no-translations` 避免 windeployqt 填充大量 Qt 默认翻译文件。

---

## Windows (MSYS2 MinGW)

### 1. 安装 MSYS2
[MSYS2 官网](https://www.msys2.org/)

### 2. 安装依赖
打开 **MSYS2 MINGW64** 终端:
```bash
pacman -Syu
# 注意: mingw-w64-x86_64-qt6-tools 提供翻译工具 lupdate/lrelease/linguist
#       以及 LinguistTools CMake 包(i18n 必需)
pacman -S \
    mingw-w64-x86_64-qt6-base \
    mingw-w64-x86_64-qt6-multimedia \
    mingw-w64-x86_64-qt6-svg \
    mingw-w64-x86_64-qt6-sql \
    mingw-w64-x86_64-qt6-tools \
    mingw-w64-x86_64-ffmpeg \
    mingw-w64-x86_64-taglib \
    mingw-w64-x86_64-ninja \
    mingw-w64-x86_64-gcc \
    mingw-w64-x86_64-cmake \
    mingw-w64-x86_64-pkgconf
```

### 3. 编译
```bash
cmake --preset debug
cmake --build --preset debug
```

### 4. 打包与部署

脚本位于 `script/bundle-msys.sh`，会在 MSYS2 MINGW64 环境下重新执行 CMake preset 构建，
并把 `WusicPlayer.exe`、Qt 运行库/插件、MinGW 运行时 DLL 与项目翻译打包到 `build/bundle-<type>/`：

```bash
./script/bundle-msys.sh debug
./script/bundle-msys.sh release

# 查看完整参数说明
./script/bundle-msys.sh --help
```

脚本需要 `cmake`、`ninja`、`windeployqt6` 与 `ldd` 可用；每次运行都会清空并重建
`build/bundle-debug` 或 `build/bundle-release`。

---

## Linux (Debian/Ubuntu)

### 1. 安装依赖
```bash
# qttools6-dev(-tools) 提供翻译工具 lupdate/lrelease/linguist 及 LinguistTools CMake 包
sudo apt install qt6-base-dev qt6-multimedia-dev qt6-svg-dev \
    qttools6-dev qttools6-dev-tools \
    libavcodec-dev libavformat-dev libavutil-dev libavfilter-dev \
    libtag1-dev libuchardet-dev \
    ninja-build pkgconf git
```

### 2. 编译
```bash
cmake --preset debug
cmake --build --preset debug
```

### 3. 测试
```bash
ctest --preset debug
```

---

## macOS

### 1. 安装依赖
```bash
brew install qt@6 ffmpeg taglib uchardet ninja pkgconf
```

### 2. 编译
```bash
cmake --preset debug \
    -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)" \
    -DFFMPEG_ROOT="$(brew --prefix ffmpeg)"
cmake --build --preset debug
```

---

## CMake 选项

| 选项                 | 默认  | 描述                                      |
| -------------------- | ----- | ----------------------------------------- |
| `WUSIC_BUILD_TESTS`  | `ON`  | 编译单元测试                              |
| `WUSIC_ENABLE_GPROF` | `OFF` | 启用 gprof 性能分析 (GCC only)            |
| `CMAKE_PREFIX_PATH`  | -     | Qt 安装路径                               |
| `FFMPEG_ROOT`        | -     | FFmpeg 安装路径 (主要用于 Windows)        |
| `CMAKE_BUILD_TYPE`   | -     | `Debug` / `Release` / `RelWithDebInfo`    |
| `WUSIC_DEBUG`        | `ON`  | 软件内部 debug 标志，主要用于控制日志等级 |

构建与自检:

```bash
cmake --preset debug        # 首次配置
cmake --build --preset debug
ctest --preset debug        # 需要 WUSIC_BUILD_TESTS=ON
```
