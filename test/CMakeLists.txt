# ============================================================================
# 单元测试(Catch2 v3)
#   - 目录 / 文件名与所测源文件一一对应, 例如:
#       test/dsl/parser.cpp          ↔ src/core/dsl/parser.{h,cpp}
#       test/library/library_repo.cpp ↔ src/model/library/library_repo.{h,cpp}
#   - 无 "tb_" 前缀; 每个测试文件编译为独立可执行文件(独立进程, 互不污染)
#   - 入口 main 由 support/main.cpp 提供(QCoreApplication + Catch2 Session)
# ============================================================================

# test_library_search_backend 与 test_command_service:
# 也不知道为什么在 PlaybackService 中添加快捷键绑定后要链接 wusic_view 才能过编译
# 先凑合用吧(^ ^;)

add_library(wusic_test_main STATIC support/main.cpp)
target_link_libraries(wusic_test_main PUBLIC Catch2::Catch2 Qt6::Core)
target_include_directories(wusic_test_main PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# 测试临时数据放在仓库内 temp/, 通过宏定位源码根
target_compile_definitions(wusic_test_main PUBLIC WUSIC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# wusic_add_test(<target> <sources...>): 注册可执行文件与 ctest 用例
function(wusic_add_test target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE wusic_test_main wusic_core wusic_headers)
    add_test(NAME ${target} COMMAND ${target})
endfunction()

# ---- core ----
wusic_add_test(test_command_sort core/command_sort.cpp)
wusic_add_test(test_theme_validation core/theme_validation.cpp)

# ---- dsl ----
wusic_add_test(test_dsl_lexer dsl/lexer.cpp)
wusic_add_test(test_dsl_parser dsl/parser.cpp)
wusic_add_test(test_dsl_registry dsl/registry.cpp)
wusic_add_test(test_dsl_evaluator dsl/evaluator.cpp)
wusic_add_test(test_dsl_integration dsl/integration.cpp)
target_link_libraries(test_dsl_integration PRIVATE wusic_model)

# ---- library ----
wusic_add_test(test_library library/library.cpp)
wusic_add_test(test_library_repo library/library_repo.cpp)
wusic_add_test(test_library_scanner library/library_scanner.cpp)
wusic_add_test(test_library_manager library/library_manager.cpp)
wusic_add_test(test_library_browse_model library/library_browse_model.cpp)
foreach(test_name
        test_library
        test_library_repo
        test_library_scanner
        test_library_manager
        test_library_browse_model)
    target_link_libraries(${test_name} PRIVATE wusic_model)
endforeach()

# ---- playlist ----
wusic_add_test(test_playlist playlist/playlist.cpp)
wusic_add_test(test_playlist_repo playlist/playlist_repo.cpp)
wusic_add_test(test_playlist_manager playlist/playlist_manager.cpp)
wusic_add_test(test_playlist_view_model playlist/playlist_view_model.cpp)
foreach(test_name
        test_playlist
        test_playlist_repo
        test_playlist_manager
        test_playlist_view_model)
    target_link_libraries(${test_name} PRIVATE wusic_model)
endforeach()

# ---- controller ----
wusic_add_test(test_playlist_controller controller/playlist_controller.cpp)
target_link_libraries(test_playlist_controller PRIVATE
    wusic_model
    wusic_controller
    wusic_service
    wusic_view
)

# ---- playback_queue ----
wusic_add_test(test_playback_queue_service playback_queue/playback_queue_service.cpp)
target_link_libraries(test_playback_queue_service PRIVATE wusic_model)

# ---- search_backend ----
wusic_add_test(test_library_search_backend search_backend/library_search_backend.cpp)
target_link_libraries(test_library_search_backend PRIVATE wusic_model wusic_controller wusic_service wusic_view)
# ---- view ----
wusic_add_test(test_w_lyrics_model view/w_lyrics_model.cpp)
wusic_add_test(test_hsv_to_rgb view/hsv_to_rgb.cpp)
target_link_libraries(test_w_lyrics_model PRIVATE wusic_view wusic_service wusic_controller wusic_model)
target_link_libraries(test_hsv_to_rgb PRIVATE wusic_view wusic_service wusic_controller wusic_model)

# ---- service ----
wusic_add_test(test_shortcuts_view_model model/shortcuts_view_model.cpp)
target_link_libraries(test_shortcuts_view_model PRIVATE wusic_model)

wusic_add_test(test_binding_store service/binding_store.cpp)
wusic_add_test(test_command_conflicts service/command_conflicts.cpp)
wusic_add_test(test_command_service service/command_service.cpp)
wusic_add_test(test_pending_tag_store service/pending_tag_store.cpp)
wusic_add_test(test_display_text_service service/display_text_service.cpp)
wusic_add_test(test_theme_service service/theme_service.cpp)
target_link_libraries(test_theme_service PRIVATE wusic_service wusic_view wusic_controller wusic_model)
target_link_libraries(test_pending_tag_store PRIVATE wusic_service)
target_link_libraries(test_binding_store PRIVATE wusic_service)
target_link_libraries(test_command_conflicts PRIVATE wusic_service)
target_link_libraries(test_command_service PRIVATE wusic_service wusic_model wusic_view)
# QSignalSpy 需要 Qt6::Test
find_package(Qt6 REQUIRED COMPONENTS Test)
target_link_libraries(test_display_text_service PRIVATE wusic_service wusic_view
                          wusic_controller wusic_model Qt6::Test)

# ---- lyrics ----
wusic_add_test(test_lrc_parser lyrics/lrc_parser.cpp)

# ---- utils ----
wusic_add_test(test_utils_file utils/file.cpp)
wusic_add_test(test_utils_path utils/path.cpp)
wusic_add_test(test_utils_audio utils/audio.cpp)
wusic_add_test(test_utils_media_file utils/media_file.cpp)
wusic_add_test(test_utils_lyrics utils/lyrics.cpp)
wusic_add_test(test_utils_meta utils/meta.cpp)
