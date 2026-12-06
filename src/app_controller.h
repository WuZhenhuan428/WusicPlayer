#pragma once

#include <QByteArray>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QVector>
#include <memory>

class PlaylistManager;
class PlaylistController;
class InMemorySearchBackend;

class PlaybackController;
class ShortcutsController;
namespace wusic::commands
{
class CommandService;
}
class MainWindow;
class StatusBarController;
class PanelCoordinator;
class PluginController;
class BuiltinThemePlugin;
class BuiltinEqPlugin;

class PlaybackService;
class PlaybackRestoreService;
class LibraryInteractionService;
class TagWritebackService;
class ThemeService;
class LibraryManager;
class PlaybackQueueService;
class NotificationService;
class DisplayTextService;

class EventBus;

class QSystemTrayIcon;

#include "app_context.h"

// NOLINTNEXTLINE(cppcoreguidelines-special-member-functions) 非可拷贝类型, 且析构必须留在 .cpp
class AppController : public QObject
{
    Q_OBJECT
public:
    explicit AppController(PlaybackController* playback_controller, QObject* parent = nullptr);
    // 不可删/不可移入头文件: 成员含 unique_ptr<不完整类型>, 析构函数必须定义在 .cpp 中,
    // 否则任何仅包含本头文件的 TU(如 mocs_compilation.cpp、main.cpp)都会因类型不完整而编译失败。
    ~AppController() override;

    void show_main_window();
    // 二次启动时由新实例发送消息触发, 把已运行实例的主窗口提到前台
    void raise_main_window();

private:
    void initialize_commands();
    void initialize_core_connections();
    void locate_current_track_in_view();
    void handle_set_sort_rule_requested();
    void handle_show_about_messagebox();
    void handle_show_desktop_lyrics_requested();

    void configure_desktop_lyrics_window_relation();
    void initialize_config();
    void save_config();

    void setup_status_bar_connections();

    void initialize_sys_tray();
    // 窗口标题 / 托盘提示: 由 DisplayTextService 的文本驱动
    void apply_display_text(const QString& text);

private:
    PlaybackController* playback_controller_ = nullptr; // main 函数注入并统一管理, 约等于持有
    std::unique_ptr<PlaylistManager> playlist_manager_;
    std::unique_ptr<PlaylistController> playlist_controller_;
    std::unique_ptr<LibraryManager> library_manager_;
    std::unique_ptr<InMemorySearchBackend> search_backend_;
    std::unique_ptr<MainWindow> main_window_;
    std::unique_ptr<wusic::commands::CommandService> command_service_;
    std::unique_ptr<ShortcutsController> shortcuts_controller_;
    std::unique_ptr<StatusBarController> status_bar_controller_;
    std::unique_ptr<PluginController> plugin_controller_;
    std::unique_ptr<BuiltinThemePlugin> builtin_dark_plugin_; // 内建主题插件(替代内置固定主题)
    std::unique_ptr<BuiltinThemePlugin> builtin_light_plugin_;
    std::unique_ptr<BuiltinEqPlugin> builtin_eq_plugin_; // 内建 EQ 插件(十段 ±12dB)

    std::unique_ptr<PlaybackService> playback_service_;
    std::unique_ptr<PlaybackRestoreService> playback_restore_service_;
    std::unique_ptr<LibraryInteractionService> library_interaction_service_;
    std::unique_ptr<TagWritebackService> tag_writeback_service_;
    std::unique_ptr<ThemeService> theme_service_;
    std::unique_ptr<PlaybackQueueService> playback_queue_service_;
    std::unique_ptr<PanelCoordinator> panel_coordinator_;
    std::unique_ptr<NotificationService> notification_service_;
    std::unique_ptr<DisplayTextService> display_text_service_;

    std::unique_ptr<EventBus> event_bus_;

    QSystemTrayIcon* sys_tray_ = nullptr;

    AppContext app_context_;

    bool has_saved_config_on_exit_    = false;
    bool locate_on_next_play_request_ = false;
    QMetaObject::Connection lyrics_follow_conn_;
};
