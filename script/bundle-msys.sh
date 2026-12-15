#!/usr/bin/env bash
#
# WusicPlayer MSYS2 MinGW64 打包脚本
# 使用 --help 查看完整用法。
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"

print_usage()
{
    cat <<'EOF'
Usage: script/bundle-msys.sh <debug|release>

将 WusicPlayer 的 MSYS2 MinGW64 构建产物打包为可直接运行的目录。

Arguments:
  debug       使用 CMake preset "debug" 构建，输出到 build/bundle-debug
  release     使用 CMake preset "release" 构建，输出到 build/bundle-release

Options:
  -h, --help  显示本帮助信息并退出

Examples:
  ./script/bundle-msys.sh debug
  ./script/bundle-msys.sh release

Notes:
  - 脚本会从项目根目录执行 cmake --preset <type> 与 cmake --build --preset <type>。
  - 目标目录 build/bundle-<type> 会先清空再重新生成。
  - 需要在 MSYS2 MINGW64 环境中运行，并已安装 CMake、Ninja、windeployqt6 与项目依赖。
  - Qt 运行库与插件由 windeployqt6 部署；MinGW 运行时 DLL 通过 ldd 查找后复制。
  - 项目翻译从 build/<type>/translations 复制到打包目录的 translations/。
EOF
}

die_usage()
{
    echo "错误: $1" >&2
    echo "使用 --help 查看完整用法。" >&2
    exit 1
}

case "${1:-}" in
    -h|--help)
        print_usage
        exit 0
        ;;
    debug|release)
        if [[ $# -gt 1 ]]; then
            die_usage "参数过多: $*"
        fi
        TYPE="$1"
        ;;
    "")
        print_usage >&2
        exit 1
        ;;
    *)
        die_usage "未知的构建类型: $1"
        ;;
esac

BUILD_DIR="${ROOT_DIR}/build/${TYPE}"
TARGET_DIR="${ROOT_DIR}/build/bundle-${TYPE}"
EXE="${BUILD_DIR}/WusicPlayer.exe"
TRANSLATIONS_SRC="${BUILD_DIR}/translations"

printf '\n\033[34m[开始打包: %s]\033[0m\n' "${TYPE}"

# 从项目根目录执行 CMake preset，避免脚本位置变化影响相对路径
cd "${ROOT_DIR}"
printf '\n\033[33m[尝试编译: %s]\033[0m\n' "${TYPE}"
cmake --preset "${TYPE}"
cmake --build --preset "${TYPE}"

if [[ ! -f "${EXE}" ]]; then
    echo "错误: 未找到构建产物: ${EXE}" >&2
    exit 1
fi

# 移除原有 bundle 目录并重建
printf '\n\033[33m[准备打包目录: %s]\033[0m\n' "${TARGET_DIR}"
if [[ -d "${TARGET_DIR}" ]]; then
    rm -rf -- "${TARGET_DIR}"
fi
mkdir -p -- "${TARGET_DIR}"

cp -- "${EXE}" "${TARGET_DIR}/"

# 部署 Qt 运行库与插件（项目自带翻译，不使用 Qt 默认翻译）
printf '\n\033[33m[部署 Qt 运行库与插件: %s]\033[0m\n' "${TARGET_DIR}/WusicPlayer.exe"
windeployqt6 --no-translations "${TARGET_DIR}/WusicPlayer.exe"

# 复制 MinGW 运行时 DLL（只复制 PATH 中 mingw64 目录下的依赖）
printf '\n\033[33m[复制 MINGW64 动态库]\033[0m\n'
DLL_LIST="$(ldd "${TARGET_DIR}/WusicPlayer.exe" | grep -i "mingw64" | awk '{print $3}' || true)"
while IFS= read -r DLL_PATH; do
    [[ -n "${DLL_PATH}" && -f "${DLL_PATH}" ]] || continue
    echo "${DLL_PATH}"
    cp -n -- "${DLL_PATH}" "${TARGET_DIR}/"
done <<< "${DLL_LIST}"

# 复制项目翻译
printf '\n\033[33m[复制翻译文件]\033[0m\n'
mkdir -p -- "${TARGET_DIR}/translations"
if [[ -d "${TRANSLATIONS_SRC}" ]]; then
    cp -r -- "${TRANSLATIONS_SRC}/." "${TARGET_DIR}/translations/"
else
    echo "警告: 未找到翻译目录 ${TRANSLATIONS_SRC}，跳过翻译复制。" >&2
fi

printf '\n\033[32m[打包完成]\033[0m\n'
echo "输出目录: ${TARGET_DIR}"
