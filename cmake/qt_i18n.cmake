# ============================================================================
# 多语言(i18n): lupdate 提取 / lrelease 编译 / .qm 部署
#
# 跨平台策略:
#   1) 优先使用 Qt LinguistTools 的导入目标 Qt6::lupdate / Qt6::lrelease,
#      由 Qt CMake 包自动定位工具(Windows 官方 Qt / MSYS2、Linux、macOS 均可用)
#   2) 回退 find_program, 兼容只装了可执行文件、没有 CMake 包的发行版
#
# 需在 WusicPlayer 目标创建之后 include(部署步骤引用了该目标)。
# ============================================================================

find_package(Qt6 COMPONENTS LinguistTools QUIET)

if(TARGET Qt6::lupdate)
    set(QT_LUPDATE_EXECUTABLE Qt6::lupdate)
else()
    # 优先 Qt6 自带的翻译工具(避免误用系统 Qt5 wrapper)
    find_program(QT_LUPDATE_EXECUTABLE
        NAMES lupdate-qt6 lupdate
        HINTS "${QT6_INSTALL_BINS}" "${CMAKE_INSTALL_PREFIX}/lib/qt6/bin" /usr/lib/qt6/bin
        DOC "Path to the Qt6 lupdate tool")
endif()

if(TARGET Qt6::lrelease)
    set(QT_LRELEASE_EXECUTABLE Qt6::lrelease)
else()
    find_program(QT_LRELEASE_EXECUTABLE
        NAMES lrelease-qt6 lrelease
        HINTS "${QT6_INSTALL_BINS}" "${CMAKE_INSTALL_PREFIX}/lib/qt6/bin" /usr/lib/qt6/bin
        DOC "Path to the Qt6 lrelease tool")
endif()

if(QT_LUPDATE_EXECUTABLE AND QT_LRELEASE_EXECUTABLE)
    set(WUSIC_TRANSLATIONS_DIR "${PROJECT_SOURCE_DIR}/translations")
    set(WUSIC_TS_FILES
        "${WUSIC_TRANSLATIONS_DIR}/wusicplayer_zh_CN.ts"
    )
    set(WUSIC_QM_DIR "${PROJECT_BINARY_DIR}/translations")

    # 更新 .ts(手动: cmake --build build --target translations_update)
    add_custom_target(translations_update
        COMMAND ${QT_LUPDATE_EXECUTABLE} ${PROJECT_SOURCE_DIR}/src
                -ts ${WUSIC_TS_FILES}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "Updating translation source files (.ts)"
    )

    # 编译 .qm(构建时自动执行)
    add_custom_command(
        OUTPUT "${WUSIC_QM_DIR}/wusicplayer_zh_CN.qm"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${WUSIC_QM_DIR}"
        COMMAND ${QT_LRELEASE_EXECUTABLE} ${WUSIC_TS_FILES}
                -qm "${WUSIC_QM_DIR}/wusicplayer_zh_CN.qm"
        DEPENDS ${WUSIC_TS_FILES}
        COMMENT "Compiling translations to .qm"
    )
    add_custom_target(translations ALL
        DEPENDS "${WUSIC_QM_DIR}/wusicplayer_zh_CN.qm"
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_FILE_DIR:WusicPlayer>/translations"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${WUSIC_QM_DIR}/wusicplayer_zh_CN.qm"
                "$<TARGET_FILE_DIR:WusicPlayer>/translations/"
        COMMENT "Deploying .qm next to the executable"
    )
    message(STATUS "i18n: lupdate/lrelease enabled")
else()
    message(WARNING "lupdate/lrelease not found; translations disabled")
endif()
