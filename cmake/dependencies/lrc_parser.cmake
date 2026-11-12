# lrc-parser: LRC 歌词解析, 以 git submodule 引入(静态库 lrc_parser)
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/thirdparty/lrc-parser/CMakeLists.txt")
    message(FATAL_ERROR
        "thirdparty/lrc-parser/ not found.\n"
        "Run:  git submodule update --init --recursive")
endif()
add_subdirectory(thirdparty/lrc-parser)
