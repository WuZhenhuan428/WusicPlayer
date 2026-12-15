# LRC 解析依赖: iconv(字符集转换) + uchardet(编码检测)

# ---- iconv ----
if(MSVC)
    # GNU libiconv 不支持 MSVC 构建; Windows 下使用单文件的 win-iconv
    include(FetchContent)
    # 子项目 cmake_minimum_required 较旧, CMP0077 为旧行为, 必须写缓存变量才能覆盖 option()
    set(WIN_ICONV_BUILD_TEST OFF CACHE BOOL "" FORCE)
    set(WIN_ICONV_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(WIN_ICONV_BUILD_EXECUTABLE OFF CACHE BOOL "" FORCE)
    set(WIN_ICONV_BUILD_STATIC ON CACHE BOOL "" FORCE)
    FetchContent_Declare(win_iconv
        GIT_REPOSITORY https://github.com/win-iconv/win-iconv.git
        GIT_TAG v0.0.11
        GIT_SHALLOW TRUE
        GIT_PROGRESS TRUE
    )
    FetchContent_MakeAvailable(win_iconv)
    target_include_directories(iconv_static PUBLIC "$<BUILD_INTERFACE:${win_iconv_SOURCE_DIR}>")
    target_compile_options(iconv_static PRIVATE /W0)
    target_compile_definitions(iconv_static PRIVATE _CRT_SECURE_NO_WARNINGS)
    # win-iconv 的 iconv() 参数是 const char**, GNU iconv 是 char**;
    # 让消费方看到的声明与现有调用点一致(ABI 相同)
    target_compile_definitions(iconv_static INTERFACE ICONV_CONST=)
    add_library(Iconv::Iconv ALIAS iconv_static)
else()
    find_package(Iconv REQUIRED)
endif()

# ---- uchardet ----
# 优先 CMake 配置包(Windows/vcpkg 提供 unofficial-uchardet, 部分发行版提供 uchardet)
find_package(uchardet CONFIG QUIET)
foreach(_candidate
        uchardet::libuchardet
        uchardet::libuchardet_static
        uchardet::uchardet)
    if(TARGET ${_candidate})
        # MSYS2 的 uchardet::uchardet 是命令行可执行文件, 不是库目标
        get_target_property(_candidate_type ${_candidate} TYPE)
        if(NOT _candidate_type STREQUAL "EXECUTABLE")
            set(_uchardet_target ${_candidate})
            break()
        endif()
    endif()
endforeach()
if(NOT _uchardet_target)
    find_package(unofficial-uchardet CONFIG QUIET)
    if(TARGET unofficial::uchardet::uchardet)
        set(_uchardet_target unofficial::uchardet::uchardet)
    endif()
endif()

# 回退 pkg-config(Linux / MSYS2; MSVC 下可能误捡 MSYS2 的 MinGW 库, 跳过)
if(NOT _uchardet_target AND NOT MSVC)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(UCHARDET IMPORTED_TARGET uchardet)
        if(TARGET PkgConfig::UCHARDET)
            set(_uchardet_target PkgConfig::UCHARDET)
        endif()
    endif()
endif()

# 回退手工查找(仅已安装的库)
if(NOT _uchardet_target AND NOT MSVC)
    find_path(UCHARDET_INCLUDE_DIR NAMES uchardet/uchardet.h)
    find_library(UCHARDET_LIBRARY NAMES uchardet)
    if(UCHARDET_INCLUDE_DIR AND UCHARDET_LIBRARY)
        add_library(Uchardet::Uchardet UNKNOWN IMPORTED)
        set_target_properties(Uchardet::Uchardet PROPERTIES
            IMPORTED_LOCATION "${UCHARDET_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${UCHARDET_INCLUDE_DIR}"
        )
        set(_uchardet_target Uchardet::Uchardet)
    endif()
endif()

# 回退 FetchContent 源码构建(Windows MSVC 无系统包时)
if(NOT _uchardet_target)
    include(FetchContent)
    # 上游 cmake_minimum_required(VERSION 3.1), CMake 4.x 需放宽最小策略版本
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "4.0")
        set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)
    endif()
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_BINARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(uchardet
        URL
            https://deb.debian.org/debian/pool/main/u/uchardet/uchardet_0.0.8.orig.tar.xz
            https://www.freedesktop.org/software/uchardet/releases/uchardet-0.0.8.tar.xz
        URL_HASH SHA256=e97a60cfc00a1c147a674b097bb1422abd9fa78a2d9ce3f3fdcc2e78a34ac5f0
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        INACTIVITY_TIMEOUT 30
        TIMEOUT 120
    )
    FetchContent_MakeAvailable(uchardet)
    if(TARGET libuchardet)
        if(MSVC)
            target_compile_options(libuchardet PRIVATE /W0)
            target_compile_definitions(libuchardet PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
        if(MSVC AND TARGET uchardet-tests)
            target_compile_options(uchardet-tests PRIVATE /W0)
        endif()
        # 构建树头文件为 src/uchardet.h, 代码按 <uchardet/uchardet.h> 引用, 补一层转发目录
        set(_uchardet_shim_dir "${CMAKE_BINARY_DIR}/generated/uchardet-include")
        file(MAKE_DIRECTORY "${_uchardet_shim_dir}/uchardet")
        file(COPY "${uchardet_SOURCE_DIR}/src/uchardet.h"
             DESTINATION "${_uchardet_shim_dir}/uchardet")
        target_include_directories(libuchardet PUBLIC "$<BUILD_INTERFACE:${_uchardet_shim_dir}>")
        set(_uchardet_target libuchardet)
    endif()
endif()

if(NOT _uchardet_target)
    message(FATAL_ERROR "uchardet not found")
endif()

if(NOT TARGET Uchardet::Uchardet)
    add_library(Uchardet::Uchardet INTERFACE IMPORTED)
    set_target_properties(Uchardet::Uchardet PROPERTIES
        INTERFACE_LINK_LIBRARIES "${_uchardet_target}"
    )
endif()
