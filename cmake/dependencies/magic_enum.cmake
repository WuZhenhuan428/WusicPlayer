# magic_enum: header-only, 以 git submodule 引入
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/thirdparty/magic_enum/CMakeLists.txt")
    message(FATAL_ERROR
        "thirdparty/magic_enum/ not found.\n"
        "Run:  git submodule update --init --recursive\n"
        "Or:   git submodule add https://github.com/Neargye/magic_enum.git thirdparty/magic_enum")
endif()
add_subdirectory(thirdparty/magic_enum)
