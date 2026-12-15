# FFmpeg: 解码/滤波器(avcodec avformat avutil avfilter)
#   - Linux / MSYS2 / Homebrew: pkg-config 自动定位
#   - Windows 预编译库: 设置 FFMPEG_ROOT 指向包含 include/ 与 lib/ 的目录
# 提供导入目标: FFMPEG::FFMPEG

# ---- 路径 1: pkg-config ----
# 显式指定 FFMPEG_ROOT 时跳过 pkg-config, 避免 MSVC 环境下误捡 MSYS2 的 MinGW 库。
if(NOT FFMPEG_ROOT AND "$ENV{FFMPEG_ROOT}" STREQUAL "")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(_FFMPEG_PC IMPORTED_TARGET
            libavcodec libavformat libavutil libavfilter)
    endif()
endif()

if(_FFMPEG_PC_FOUND)
    if(NOT TARGET FFMPEG::FFMPEG)
        add_library(FFMPEG::FFMPEG INTERFACE IMPORTED)
        target_link_libraries(FFMPEG::FFMPEG INTERFACE PkgConfig::_FFMPEG_PC)
    endif()
    set(FFmpeg_FOUND TRUE)
    return()
endif()

# ---- 路径 2: 手工查找(Windows 预编译 FFmpeg) ----
include(FindPackageHandleStandardArgs)

# 指定 FFMPEG_ROOT 时只在该目录查找, 避免误捡 PATH 里其它工具链(如 MSYS2)的头文件/库
set(_FFmpeg_FIND_OPTS)
if(FFMPEG_ROOT OR NOT "$ENV{FFMPEG_ROOT}" STREQUAL "")
    set(_FFmpeg_FIND_OPTS NO_DEFAULT_PATH)
endif()

find_path(FFmpeg_INCLUDE_DIR
    NAMES libavcodec/avcodec.h
    PATHS ${FFMPEG_ROOT} $ENV{FFMPEG_ROOT}
    PATH_SUFFIXES include ffmpeg
    ${_FFmpeg_FIND_OPTS}
)

set(_FFmpeg_LIBS)
set(_FFmpeg_REQUIRED_VARS FFmpeg_INCLUDE_DIR)

foreach(_lib IN ITEMS avcodec avformat avutil avfilter)
    find_library(FFmpeg_${_lib}_LIBRARY
        NAMES ${_lib}
        PATHS ${FFMPEG_ROOT} $ENV{FFMPEG_ROOT}
        PATH_SUFFIXES lib
        ${_FFmpeg_FIND_OPTS}
    )
    list(APPEND _FFmpeg_LIBS ${FFmpeg_${_lib}_LIBRARY})
    list(APPEND _FFmpeg_REQUIRED_VARS FFmpeg_${_lib}_LIBRARY)
    mark_as_advanced(FFmpeg_${_lib}_LIBRARY)
endforeach()

find_package_handle_standard_args(FFmpeg
    REQUIRED_VARS ${_FFmpeg_REQUIRED_VARS}
)

if(FFmpeg_FOUND AND NOT TARGET FFMPEG::FFMPEG)
    add_library(FFMPEG::FFMPEG INTERFACE IMPORTED)
    set_target_properties(FFMPEG::FFMPEG PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${FFmpeg_INCLUDE_DIR}"
        INTERFACE_LINK_LIBRARIES "${_FFmpeg_LIBS}"
    )
endif()

mark_as_advanced(FFmpeg_INCLUDE_DIR)

if(NOT FFmpeg_FOUND)
    message(FATAL_ERROR
        "FFmpeg not found (avcodec/avformat/avutil/avfilter).\n"
        "  Linux/MSYS2: install the FFmpeg development packages (pkg-config).\n"
        "  Windows:     set FFMPEG_ROOT to the directory containing include/ and lib/")
endif()
