# ============================================================================
# 单元测试: Catch2 v3(测试框架) + CTest 注册
#   - 由 WUSIC_BUILD_TESTS 控制; 关闭时直接返回
#   - Catch2 以 git submodule 引入, 构建为独立库(非单头文件)
#   - 测试源码目录约定见 test/CMakeLists.txt
# ============================================================================

if(NOT WUSIC_BUILD_TESTS)
    return()
endif()

if(NOT EXISTS "${PROJECT_SOURCE_DIR}/thirdparty/Catch2/CMakeLists.txt")
    message(FATAL_ERROR
        "thirdparty/Catch2/ not found.\n"
        "Run:  git submodule update --init --recursive")
endif()

# 关闭 Catch2 自带的测试/示例/安装项
set(CATCH_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(CATCH_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CATCH_BUILD_EXTRA_TESTS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/Catch2)

# 全局 -Werror 不适用于第三方源码
if(MSVC)
    target_compile_options(Catch2 PRIVATE /W0)
    if(TARGET Catch2WithMain)
        target_compile_options(Catch2WithMain PRIVATE /W0)
    endif()
else()
    target_compile_options(Catch2 PRIVATE -w)
    if(TARGET Catch2WithMain)
        target_compile_options(Catch2WithMain PRIVATE -w)
    endif()
endif()

enable_testing()
add_subdirectory(test)
