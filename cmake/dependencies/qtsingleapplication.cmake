# QtSingleApplication: 单实例运行 + 二次启动消息传递(qt-solutions 子模块)
#
# 上游只提供 qmake 工程(qtsingleapplication.pri), 没有 CMake 支持,
# 这里手工把其源码编成静态库 QtSingleApplication::QtSingleApplication。
#
# 注意:
#  - 只编译 qtsingleapplication.cpp / qtlocalpeer.cpp 两个 TU。
#    qtlockedfile 的实现由 qtlocalpeer.cpp 以 "namespace QtLP_Private { #include ... }"
#    方式内联包含, 单独编译 qtlockedfile_*.cpp 会因命名空间不匹配而报错。
#  - 头文件含 Q_OBJECT, 必须开启 AUTOMOC, 否则链接期报 vtable/staticMetaObject 未定义。
set(WUSIC_QTSA_DIR "${PROJECT_SOURCE_DIR}/thirdparty/qt-solutions/qtsingleapplication/src")
if(NOT EXISTS "${WUSIC_QTSA_DIR}/qtsingleapplication.cpp")
    message(FATAL_ERROR
        "thirdparty/qt-solutions/ not found.\n"
        "Run:  git submodule update --init --recursive")
endif()

add_library(qtsingleapplication STATIC
    "${WUSIC_QTSA_DIR}/qtsingleapplication.cpp"
    "${WUSIC_QTSA_DIR}/qtlocalpeer.cpp"
)
add_library(QtSingleApplication::QtSingleApplication ALIAS qtsingleapplication)

set_target_properties(qtsingleapplication PROPERTIES
    AUTOMOC ON
    POSITION_INDEPENDENT_CODE ON
)
target_include_directories(qtsingleapplication PUBLIC "${WUSIC_QTSA_DIR}")
target_link_libraries(qtsingleapplication PUBLIC Qt6::Core Qt6::Widgets Qt6::Network)

# Qt 6.10 起 qChecksum(const char*, qsizetype, ...) 被标记 deprecated,
# 而本项目全局启用 -Werror。第三方代码不修改, 仅对该目标关闭该告警。
if(MSVC)
    target_compile_options(qtsingleapplication PRIVATE /wd4996)
else()
    target_compile_options(qtsingleapplication PRIVATE -Wno-deprecated-declarations)
endif()
