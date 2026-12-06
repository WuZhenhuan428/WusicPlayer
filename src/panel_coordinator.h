#pragma once

#include "core/command/command_contributor.h"

#include <QObject>
#include <QPointer>

class EQWidget;
class LibrarySettingsPage;
class LanguageSettingsPage;
class LibraryManager;
class LogViewerDialog;
class LyricsSettingPanel;
class PlaylistController;
class SearchPanel;
class SettingsPanel;
class ShortcutsController;
class ShortcutsPanel;
class ThemeSettingsPage;
class PluginPanel;
class DisplayWidget;

struct AppContext;
class InMemorySearchBackend;
class ThemeService;
class PlaybackController;
class MainWindow;
class LogSinkGui;

/**
 * @brief UI 面板编排:所有浮动面板/对话框的创建、显示、生命周期,
 *        快捷键注册,以及设置面板的事件过滤。
 *
 * 依赖均为非拥有注入;面板对象为 QPointer 懒创建(可复用的 hide/show)。
 * AppController(组合根)只负责创建本对象并连接入口信号。
 */
class PanelCoordinator : public QObject, public wusic::commands::ICommandContributor
{
    Q_OBJECT
public:
    PanelCoordinator(AppContext& ctx, QObject* parent = nullptr);

    // 快捷键呈现层由组合根创建后注入(命令由各组件自行声明)
    [[nodiscard]] ShortcutsController* shortcuts_controller() const;
    void set_shortcuts_controller(ShortcutsController* controller);

    // ---- ICommandContributor: 面板开关 ----
    [[nodiscard]] QVector<wusic::commands::CommandSpec> command_specs() const override;
    void bind_commands(wusic::commands::CommandRegistry& registry) override;
    [[nodiscard]] QWidget* command_host() const override;

    // 设置/快捷键/搜索面板的 sub config 写入(应用退出时调用)
    void save_panel_configs();

public slots:
    void open_settings_panel();                          // 默认页
    void open_settings_panel_page(const QString& title); // 指定页(如 "Media Library"/"Lyrics")
    void open_search_panel();
    void open_eq_widget();
    void open_log_viewer();

    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void ensure_settings_panel();
    void ensure_shortcuts_page();
    void ensure_display_page();
    void ensure_search_panel();
    void ensure_log_viewer();

    // ---- 非拥有依赖 ----
    AppContext& ctx_;

    // ---- 拥有(懒创建,可复用) ----
    QPointer<SettingsPanel> settings_panel_;
    QPointer<ShortcutsPanel> shortcuts_panel_;
    QPointer<ShortcutsController> shortcuts_controller_;
    QPointer<SearchPanel> search_panel_;
    QPointer<LyricsSettingPanel> lyrics_settings_panel_;
    QPointer<ThemeSettingsPage> theme_settings_page_;
    QPointer<LibrarySettingsPage> library_settings_page_;
    QPointer<LanguageSettingsPage> language_settings_page_;
    QPointer<PluginPanel> plugin_panel_;
    QPointer<DisplayWidget> display_page_;

    QPointer<LogViewerDialog> log_viewer_;
    QPointer<EQWidget> eq_widget_;
};
