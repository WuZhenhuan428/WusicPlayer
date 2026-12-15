# Taglib: 音频标签读写(优先系统 CMake 包, 缺失时 FetchContent 源码构建)
find_package(Taglib QUIET)

if(NOT TARGET Taglib::Taglib AND NOT TARGET Taglib::taglib AND NOT TARGET taglib
   AND (MSVC OR NOT Taglib_FOUND))
    include(FetchContent)
    # 用普通变量覆盖子项目的 option(); 结束后恢复, 避免影响其他目标
    set(_wusic_saved_build_shared_libs "${BUILD_SHARED_LIBS}")
    set(_wusic_saved_build_testing "${BUILD_TESTING}")
    set(_wusic_saved_build_examples "${BUILD_EXAMPLES}")
    set(_wusic_saved_build_bindings "${BUILD_BINDINGS}")
    set(_wusic_saved_with_zlib "${WITH_ZLIB}")

    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_TESTING OFF)
    set(BUILD_EXAMPLES OFF)
    set(BUILD_BINDINGS OFF)
    set(WITH_ZLIB OFF)

    FetchContent_Declare(taglib
        GIT_REPOSITORY https://github.com/taglib/taglib.git
        GIT_TAG v2.3.2
        GIT_SHALLOW TRUE
        GIT_SUBMODULES_RECURSE TRUE
        GIT_PROGRESS TRUE
    )
    FetchContent_MakeAvailable(taglib)

    set(BUILD_SHARED_LIBS "${_wusic_saved_build_shared_libs}")
    set(BUILD_TESTING "${_wusic_saved_build_testing}")
    set(BUILD_EXAMPLES "${_wusic_saved_build_examples}")
    set(BUILD_BINDINGS "${_wusic_saved_build_bindings}")
    set(WITH_ZLIB "${_wusic_saved_with_zlib}")

    if(TARGET tag)
        # TagLib 的构建树目标名为 tag; 头文件在源码树中按子目录存放,
        # 但安装布局是扁平的, 而项目使用 <taglib/xxx.h> 引用, 这里生成一个扁平转发目录。
        set(_taglib_shim_dir "${CMAKE_BINARY_DIR}/generated/taglib-include")
        file(GLOB_RECURSE _taglib_headers
             "${taglib_SOURCE_DIR}/taglib/*.h"
             "${taglib_SOURCE_DIR}/taglib/*.tcc")
        foreach(_header IN LISTS _taglib_headers)
            get_filename_component(_header_name "${_header}" NAME)
            configure_file("${_header}" "${_taglib_shim_dir}/taglib/${_header_name}" COPYONLY)
        endforeach()
        foreach(_gen_header IN ITEMS config.h taglib_config.h)
            if(EXISTS "${taglib_BINARY_DIR}/${_gen_header}")
                configure_file("${taglib_BINARY_DIR}/${_gen_header}"
                               "${_taglib_shim_dir}/taglib/${_gen_header}" COPYONLY)
            endif()
        endforeach()
        target_include_directories(tag PUBLIC "$<BUILD_INTERFACE:${_taglib_shim_dir}>")
        if(MSVC)
            target_compile_options(tag PRIVATE /W0)
            target_compile_definitions(tag PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
    endif()
endif()

# 统一目标名: 部分发行版的 CMake 配置不创建目标
if(NOT TARGET Taglib::Taglib)
    if(TARGET Taglib::taglib)
        add_library(Taglib::Taglib ALIAS Taglib::taglib)
    elseif(TARGET taglib)
        add_library(Taglib::Taglib ALIAS taglib)
    elseif(TARGET tag)
        add_library(Taglib::Taglib ALIAS tag)
    elseif(NOT MSVC)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(TAGLIB_PC REQUIRED IMPORTED_TARGET taglib)
        add_library(Taglib::Taglib ALIAS PkgConfig::TAGLIB_PC)
        message(STATUS "Taglib: using pkg-config (no CMake target provided)")
    else()
        message(FATAL_ERROR "Taglib not found")
    endif()
endif()
