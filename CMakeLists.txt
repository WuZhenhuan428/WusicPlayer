# ============================================================================
# WusicPlayer 顶层构建入口
#
# 本文件只做"全局配置 + 编排"; 具体逻辑拆分到:
#   cmake/dependencies/<lib>.cmake  第三方依赖定位/引入(每个库一个脚本)
#   cmake/qt_i18n.cmake             多语言(lupdate/lrelease/.qm 部署)
#   cmake/test.cmake                单元测试(Catch2 + CTest)
#   cmake/sanitize.cmake            ASan 选项
#   cmake/gprof.cmake               gprof 选项
# ============================================================================

cmake_minimum_required(VERSION 3.24)
project(WusicPlayer LANGUAGES CXX)

# MSVC 尚不支持 CXX26 标准方言映射; 项目实际只用到了 C++23 特性
if(MSVC)
    set(CMAKE_CXX_STANDARD 23)
else()
    set(CMAKE_CXX_STANDARD 26)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(WUSIC_BUILD_TESTS "Build unit tests" ON)
option(WUSIC_ENABLE_GPROF "Enable gprof instrumentation (-pg)" OFF)
option(WUSIC_USE_ASAN "Enable AddressSanitizer on \'sanitize\' preset" OFF)

# Use Static Reflection
# 注意: 只对本项目(C++26)的目标生效; 第三方目标可能使用更低标准,
# 全局 -freflection 会让它们直接编译失败。故以变量形式交给 wusic_headers 的 INTERFACE 传播。
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU")
    set(WUSIC_REFLECTION_FLAG "-freflection")
endif()

if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Werror -Wall -Wextra)
elseif (CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
    add_compile_options(/W4 /utf-8)
    add_compile_definitions(NOMINMAX)
endif ()

include(cmake/sanitize.cmake)
include(cmake/gprof.cmake)

# ---- 第三方依赖 ----
include(cmake/dependencies/qt6.cmake)
include(cmake/dependencies/ffmpeg.cmake)
include(cmake/dependencies/taglib.cmake)
include(cmake/dependencies/threads.cmake)
include(cmake/dependencies/magic_enum.cmake)
include(cmake/dependencies/qtsingleapplication.cmake)

qt_standard_project_setup()

include(cmake/dependencies/uchardet.cmake)

add_subdirectory(src)

# ---- 多语言(需在 WusicPlayer 目标创建之后) ----
include(cmake/qt_i18n.cmake)

# ---- 单元测试(由 WUSIC_BUILD_TESTS 控制) ----
include(cmake/test.cmake)

if(WIN32)
   set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE ON)
endif()

include(GNUInstallDirs)

install(TARGETS WusicPlayer
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET WusicPlayer
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

# Convenience launcher for the sanitize preset: the binary already links
# libasan, so only per-process options are needed (never preload it globally).
if (WUSIC_USE_ASAN)
    add_custom_target(run_sanitize
        COMMAND ${CMAKE_COMMAND} -E env
                "LD_PRELOAD="
                "ASAN_OPTIONS=detect_leaks=1:abort_on_error=1:symbolize=1"
                "LSAN_OPTIONS=suppressions=${CMAKE_SOURCE_DIR}/cmake/lsan.supp:print_suppressions=0"
                $<TARGET_FILE:WusicPlayer>
        DEPENDS WusicPlayer
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        USES_TERMINAL
    )
endif()
