#include "app_controller.h"

#include "controller/playback_controller.h"
#include "controller/playlist_controller.h"
#include "controller/plugin_controller/plugin_controller.h"
#include "controller/search_backend/in_memory_search_backend.h"
#include "controller/shortcuts_controller.h" // IWYU pragma: keep
#include "controller/status_bar_controller.h"
#include "core/config_manager/config_manager.h"
#include "core/config_manager/i_configurable.h"
#include "core/eq/builtin/builtin_eq_plugin.h"
#include "core/event_bus.h"
#include "core/logger/log_sink_gui.h"
#include "core/notification_types.h"
#include "core/theme/builtin/builtin_theme_ids.h"
#include "core/theme/builtin/builtin_theme_plugin.h"
#include "core/theme/builtin/wusic_dark_palette.h"
#include "core/theme/builtin/wusic_light_palette.h"
#include "core/theme/theme_manager.h"
#include "core/types.h"
#include "core/utils/icon.hpp"
#include "model/library/library_manager.h"
#include "model/playback_queue/playback_queue_service.h"
#include "model/playlist/playlist_manager.h"
#include "panel_coordinator.h"
#include "plugin/i_eq_plugin.h"
#include "service/command/command_service.h"
#include "service/display_text_service.h"
#include "service/library_interaction_service.h"
#include "service/notification_service/notification_service.h"
#include "service/playback_restore_service.h"
#include "service/playback_service.h"
#include "service/tag_writeback_service.h"
#include "service/theme_service.h"
#include "view/dialogs/about_info_dialog.h"
#include "view/main_window.h"
#include "view/playlist/playlist_widgets.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonObject>
#include <QKeySequence>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QShortcut>
#include <QStandardPaths>
#include <QString>
#include <QStyleHints>
#include <QSystemTrayIcon>
#include <QThread>
#include <QTimer>
#include <QTreeView>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("app_controller", {"console", "gui"});
} // namespace

// 构造顺序: 独立组件 -> Controller -> (AppContext) -> Service
AppController::AppController(PlaybackController* playback_controller, QObject* parent) :
    QObject(parent), playback_controller_(playback_controller),
    playlist_manager_(std::make_unique<PlaylistManager>()),
    playlist_controller_(
        std::make_unique<PlaylistController>(playlist_manager_.get(), nullptr, this)),
    library_manager_(std::make_unique<LibraryManager>()),
    // 搜索面板:搜索当前播放列表(数据库 FTS5 仅媒体库控件使用)
    search_backend_(std::make_unique<InMemorySearchBackend>(playlist_controller_.get())),
    main_window_(std::make_unique<MainWindow>(playback_controller_, playlist_controller_.get())),
    status_bar_controller_(std::make_unique<StatusBarController>(main_window_->statusBar(), this)),
    plugin_controller_(std::make_unique<PluginController>(this)),
    event_bus_(std::make_unique<EventBus>())
{
    // 先构造 AppContext 引用的服务, 再构建上下文——
    // theme_service_ 必须在 app_context_ 之前构造, 否则上下文里是空指针
    // (PanelCoordinator/ThemeSettingsPage 会 connect/解引用 null → 段错误)。
    theme_service_        = std::make_unique<ThemeService>(this);
    // 展示文本(窗口标题/托盘提示): PanelCoordinator 的 Display 页需要它, 故先于 app_context_ 构造
    display_text_service_ = std::make_unique<DisplayTextService>(this);

    // 其他资源初始化
    this->app_context_    = {
        .main_window              = this->main_window_.get(),
        .playback_controller      = this->playback_controller_,
        .playlist_controller      = this->playlist_controller_.get(),
        .playlist_manager         = this->playlist_manager_.get(),
        .theme_service            = this->theme_service_.get(),
        .in_memory_search_backend = this->search_backend_.get(),
        .log_sink_gui =
            dynamic_cast<LogSinkGui*>(LoggerManager::instance().get_sink_by_name("gui").get()),
        .library_manager      = this->library_manager_.get(),
        .plugin_controller    = this->plugin_controller_.get(),
        .event_bus            = this->event_bus_.get(),
        .display_text_service = this->display_text_service_.get(),
    };
    // 面板编排:设置/搜索/EQ/快捷键(构造时注册默认快捷键)
    panel_coordinator_           = std::make_unique<PanelCoordinator>(app_context_, this);
    // Services 初始化
    playback_service_            = std::make_unique<PlaybackService>(app_context_, this);
    playback_restore_service_    = std::make_unique<PlaybackRestoreService>(app_context_, this);
    library_interaction_service_ = std::make_unique<LibraryInteractionService>(app_context_, this);
    tag_writeback_service_       = std::make_unique<TagWritebackService>(app_context_, this);
    playback_queue_service_      = std::make_unique<PlaybackQueueService>(app_context_, this);
    notification_service_        = std::make_unique<NotificationService>(app_context_, this);

    this->initialize_sys_tray();

    // ---- 窗口标题 / 托盘提示 ----
    connect(playback_service_.get(), &PlaybackService::sgn_track_display_meta,
            display_text_service_.get(), &DisplayTextService::update_meta);
    connect(display_text_service_.get(), &DisplayTextService::sgn_display_text_changed, this,
            &AppController::apply_display_text);
    apply_display_text(display_text_service_->display_text());

    // ---- 初始化结束 ---- //

    notification_service_->add_display(status_bar_controller_.get());

    // 插件: 启动扫描可执行文件旁的 plugins/ 目录(不存在则创建)
    // styles/ 由 Qt 的 QStyleFactory 自行发现, 不交给 Wusic 插件管理器
    const QString plugins_dir = QCoreApplication::applicationDirPath() + QStringLiteral("/plugins");
    QDir().mkpath(plugins_dir);
    plugin_controller_->scan_directory(
        plugins_dir, QStringList{QString::fromLatin1(wusic::kQtStylePluginDirName)});

    // 内建主题插件: 替代原有 register_builtin_palette, 统一走 PluginManager 内建通路
    builtin_dark_plugin_ = std::make_unique<BuiltinThemePlugin>(
        QString::fromLatin1(wusic::theme::builtin::kDarkThemeId), QStringLiteral("Wusic Dark"),
        QStringLiteral("1.0.0"), QStringLiteral("Built-in dark theme"),
        QStringLiteral("WusicPlayer"), QVector<QString>{QStringLiteral("theme")}, dark_palette());
    builtin_light_plugin_ = std::make_unique<BuiltinThemePlugin>(
        QString::fromLatin1(wusic::theme::builtin::kLightThemeId), QStringLiteral("Wusic Light"),
        QStringLiteral("1.0.0"), QStringLiteral("Built-in light theme"),
        QStringLiteral("WusicPlayer"), QVector<QString>{QStringLiteral("theme")}, light_palette());
    plugin_controller_->register_builtin(builtin_dark_plugin_.get());
    plugin_controller_->register_builtin(builtin_light_plugin_.get());
    // 主题管理器改为从 PluginManager 获取主题插件(内建 + 外部 .so)
    ThemeManager::instance().set_plugin_manager(plugin_controller_->plugin_manager());
    // 验证内建插件通路: builtin 条目应能取到两个内建主题插件
    QStringList builtin_theme_names;
    QStringList external_theme_names;
    for (const ThemeEntry& entry : ThemeManager::instance().themes()) {
        if (entry.kind == ThemeKind::Builtin) {
            builtin_theme_names.push_back(entry.name);
        } else if (entry.kind == ThemeKind::WusicThemePlugin) {
            external_theme_names.push_back(entry.name);
        }
    }
    logger->debug("[PLUGIN] builtin themes: {}", builtin_theme_names.join(QStringLiteral(", ")));
    logger->debug("[PLUGIN] external themes: {}", external_theme_names.join(QStringLiteral(", ")));

    // 内建 EQ 插件(十段 ±12dB): 验证 register_builtin 的 EQ 通路
    builtin_eq_plugin_ = std::make_unique<BuiltinEqPlugin>();
    plugin_controller_->register_builtin(builtin_eq_plugin_.get());
    const auto eq_plugins = plugin_controller_->plugin_manager()->plugins<IEqPlugin>();
    logger->debug("[PLUGIN] eq plugins: {} (builtin bands: {})", eq_plugins.size(),
                  eq_plugins.isEmpty() ? 0 : eq_plugins.first()->eq_config().bands.size());

    // 媒体库控件(左侧播放列表下方):注入库与队列服务
    main_window_->library_browser()->set_library_manager(library_manager_.get());
    main_window_->library_browser()->set_playback_queue_service(playback_queue_service_.get());

    // 音乐库:注入播放列表(解析曲目引用)、初始化数据库、启动初始扫描
    playlist_manager_->set_library_manager(library_manager_.get());
    const QString data_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(data_dir);
    // 最小通知通路:库扫描完成 → EventBus → NotificationService → 状态栏临时消息
    connect(library_manager_.get(), &LibraryManager::sgn_scan_finished, this, [this]() {
        QString text = tr("Library scan finished");
        if (library_manager_->last_scan_reconciled()) {
            const int removed = library_manager_->last_scan_removed();
            const int merged  = library_manager_->last_scan_merged();
            const int missing = static_cast<int>(library_manager_->missing_roots().size());
            if (removed > 0 || merged > 0) {
                text = tr("Library refreshed: %1 stale removed, %2 duplicates merged")
                           .arg(removed)
                           .arg(merged);
            } else if (missing > 0) {
                text = tr("Library refreshed: %1 root(s) unavailable, entries kept").arg(missing);
            }
        }
        const int skipped = library_manager_->last_scan_skipped_not_audio();
        if (skipped > 0) {
            text += QLatin1Char(' ') + tr("(%1 unrecognizable file(s) skipped)").arg(skipped);
        }
        event_bus_->publish(EventBus::Topic::NotificationShown,
                            AppNotification{AppNotification::Level::Info, text, 5000});
    });
    if (library_manager_->initialize(data_dir + "/library.db")) {
        library_manager_->start_scan();
    }

    initialize_commands();
    initialize_config();
    playback_restore_service_->restore();
    initialize_core_connections();
    configure_desktop_lyrics_window_relation();

    // 面板入口信号 → PanelCoordinator(组合根不再中转)
    connect(main_window_.get(), &MainWindow::sgn_oepn_search_panel_requested,
            panel_coordinator_.get(), &PanelCoordinator::open_search_panel);
    connect(main_window_.get(), &MainWindow::sgn_open_log_viewer_requested,
            panel_coordinator_.get(), &PanelCoordinator::open_log_viewer);
    connect(main_window_.get(), &MainWindow::sgn_open_settings_panel_requested,
            panel_coordinator_.get(), &PanelCoordinator::open_settings_panel);
    connect(main_window_.get(), &MainWindow::sgn_show_desktop_lirics_requested, this,
            &AppController::handle_show_desktop_lyrics_requested);
    connect(main_window_.get(), &MainWindow::sgn_about_to_close, this, &AppController::save_config);

    connect(qApp, &QCoreApplication::aboutToQuit, this, &AppController::save_config);

    this->setup_status_bar_connections();
}

// 必须定义在这里: 成员为 std::unique_ptr<不完整类型>, 若让析构函数在头文件中隐式生成,
// 任何仅包含 app_controller.h 的 TU(如 mocs_compilation.cpp / main.cpp)都会要求类型完整。
AppController::~AppController() = default;

void AppController::show_main_window()
{
    if (main_window_) {
        main_window_->show();
    }
}

void AppController::raise_main_window()
{
    if (!main_window_) {
        return;
    }
    // 可能被最小化或被托盘隐藏(closeEvent 隐藏而非退出): 恢复显示, 但保留最大化状态
    main_window_->setWindowState(main_window_->windowState() & ~Qt::WindowMinimized);
    main_window_->show();
    main_window_->raise();
    main_window_->activateWindow();
}

void AppController::initialize_core_connections()
{
    PlaylistController* playlist_controller = playlist_controller_.get();
    PlaybackController* playback_controller = playback_controller_;
    LibraryBrowserWidget* library_browser   = main_window_->library_browser();
    SongTableView* song_table_view          = main_window_->song_table_view();
    SidePanel* side_panel                   = main_window_->side_panel();
    // DesktopLyricsWidget* desktopLyrics = main_window_->desktop_lyrics_widget();

    playback_service_->bind();
    connect(playback_service_.get(), &PlaybackService::sgn_request_locate_current_track, this,
            &AppController::locate_current_track_in_view);

    // 媒体库控件:双击曲目 → 队列入队即播(积累期经 play_track_in_ui 播放)
    connect(playback_queue_service_.get(), &PlaybackQueueService::sgn_play_requested, this,
            [this](const QueueItem& item) { main_window_->play_track_in_ui(item.filepath); });
    connect(
        library_browser, &LibraryBrowserWidget::sgn_play_requested, this,
        [this](const TrackId& track_id) { playback_queue_service_->play_library_track(track_id); });
    connect(library_browser, &LibraryBrowserWidget::sgn_play_tracks_requested, this,
            [this](const QVector<TrackId>& track_ids) {
                for (const TrackId& tid : track_ids) {
                    playback_queue_service_->play_library_track(tid);
                }
            });
    connect(library_browser, &LibraryBrowserWidget::sgn_add_tracks_to_playlist, this,
            [this](const PlaylistId& dst_pid, const QVector<TrackId>& track_ids) {
                playlist_controller_->add_library_tracks(dst_pid, track_ids);
            });
    connect(library_browser, &LibraryBrowserWidget::sgn_refresh_library_requested, this,
            [this]() { library_manager_->start_scan(); });
    // 媒体库拖入播放列表树 → 添加到对应列表;拖入歌曲表 → 添加到当前列表
    connect(main_window_->playlist_tree_widget(), &PlaylistTreeWidget::sgn_library_tracks_dropped,
            this, [this](const PlaylistId& pid, const QVector<TrackId>& track_ids) {
                playlist_controller_->add_library_tracks(pid, track_ids);
            });
    // 播放列表条目拖入播放列表树 → 复制到目标列表(列表→列表)
    connect(main_window_->playlist_tree_widget(), &PlaylistTreeWidget::sgn_playlist_entries_dropped,
            this,
            [this](const PlaylistId& src_pid, const PlaylistId& dst_pid,
                   const QVector<EntryId>& entry_ids) {
                playlist_controller_->copy_tracks_to_playlist(src_pid, entry_ids, dst_pid);
            });
    connect(song_table_view, &SongTableView::sgn_library_tracks_dropped, this,
            [this](const QVector<TrackId>& track_ids) {
                playlist_controller_->add_library_tracks(
                    playlist_controller_->current_playlist_id(), track_ids);
            });
    // Add to Playlist 目标列表(含当前列表,库曲目可入任意列表)
    library_browser->set_playlist_list_provider([this]() {
        QVector<QPair<PlaylistId, QString>> lists;
        const auto all = playlist_controller_->playlists();
        for (const auto& pl : all) {
            if (pl) {
                lists.push_back({pl->id(), pl->name()});
            }
        }
        return lists;
    });
    connect(library_browser, &LibraryBrowserWidget::sgn_open_library_settings_requested, this,
            [this]() { panel_coordinator_->open_settings_panel_page("Media Library"); });

    library_interaction_service_->bind();
    connect(song_table_view, &SongTableView::sgn_track_property_requested,
            tag_writeback_service_.get(), &TagWritebackService::request_track_property);

    // ---- 标签写回: 唯一入口 + 状态收敛 + 退出 flush ----
    side_panel->set_tag_writer([this](const QString& path, const QMap<QString, QStringList>& tags) {
        tag_writeback_service_->submit(path, tags, TagWritebackService::WriteOrigin::LyricsPanel);
    });
    connect(tag_writeback_service_.get(), &TagWritebackService::sgn_meta_updated, this,
            [library_browser](const QString& path, [[maybe_unused]] const TrackMetaData& refreshed,
                              const QSet<QString>& changed) {
                if (auto* model = library_browser->model()) {
                    model->on_meta_updated({path}, changed);
                }
            });
    connect(tag_writeback_service_.get(), &TagWritebackService::sgn_write_failed, this,
            [this](const QString& path, const QString& error) {
                const QString name = QFileInfo(path).fileName();
                event_bus_->publish(EventBus::Topic::NotificationShown,
                                    AppNotification{
                                        AppNotification::Level::Warn,
                                        tr("Failed to write tags: %1 (%2)").arg(name, error),
                                        6000,
                                    });
            });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() {
        if (tag_writeback_service_) {
            tag_writeback_service_->flush_all(3000);
        }
    });
    // 启动恢复: 丢弃上次未提交的修改、清扫 staging、按文件重同步
    tag_writeback_service_->recover_after_crash();

    auto* lyrics_model = qobject_cast<WLyricsModel*>(side_panel->get_lyrics_panel()->model());
    connect(playback_controller, &PlaybackController::sgn_position_changed,
            side_panel->get_lyrics_panel(), &WLyricsPanel::scroll_by_position);
    connect(side_panel, &SidePanel::sgn_desktop_lyrics_config_requested, this,
            [this]() { panel_coordinator_->open_settings_panel_page("Lyrics"); });

    if (lyrics_model) {
        lyrics_follow_conn_ =
            connect(playback_controller, &PlaybackController::sgn_position_changed, lyrics_model,
                    &WLyricsModel::set_current_position);
        connect(lyrics_model, &WLyricsModel::current_line_changed, this,
                [this](const QString& curr_text, const QString& next_text) {
                    main_window_->desktop_lyrics_widget()->set_lrc_line(curr_text, next_text);
                });
        connect(lyrics_model, &WLyricsModel::current_line_changed, this,
                [this]() { main_window_->desktop_lyrics_widget()->update_line_color(); });
        connect(lyrics_model, &WLyricsModel::sgn_use_timeline_follow, this,
                [this, playback_controller, lyrics_model](bool enable) {
                    if (enable) {
                        if (!lyrics_follow_conn_) {
                            lyrics_follow_conn_ = connect(
                                playback_controller, &PlaybackController::sgn_position_changed,
                                lyrics_model, &WLyricsModel::set_current_position);
                        }
                        return;
                    }

                    if (lyrics_follow_conn_) {
                        disconnect(lyrics_follow_conn_);
                        lyrics_follow_conn_ = QMetaObject::Connection{};
                    }
                });
    }

    connect(main_window_.get(), &MainWindow::sgn_create_playlist_requested, playlist_controller,
            &PlaylistController::create_new_playlist);
    connect(main_window_.get(), &MainWindow::sgn_set_sort_rule_requested, this,
            &AppController::handle_set_sort_rule_requested);
    connect(main_window_.get(), &MainWindow::sgn_show_about_messagebox_requested, this,
            &AppController::handle_show_about_messagebox);
    connect(main_window_.get(), &MainWindow::sgn_open_eq_widget_requested, panel_coordinator_.get(),
            &PanelCoordinator::open_eq_widget);

    auto* locate_shortcut = new QShortcut(QKeySequence(Qt::Key_Tab), song_table_view->tree_view());
    locate_shortcut->setContext(Qt::WidgetShortcut);
    connect(locate_shortcut, &QShortcut::activated, this,
            [this]() { locate_current_track_in_view(); });
}

void AppController::locate_current_track_in_view()
{
    auto* playlist_controller = playlist_controller_.get();
    auto* song_table_view     = main_window_ ? main_window_->song_table_view() : nullptr;
    if (!playlist_controller || !song_table_view) {
        return;
    }

    auto* view  = song_table_view->tree_view();
    auto* model = playlist_controller->view_model();
    if (!view || !model) {
        return;
    }

    const QModelIndex index = model->get_current_track_index();
    if (!index.isValid()) {
        return;
    }

    view->scrollTo(index.siblingAtColumn(1), QAbstractItemView::PositionAtCenter);
    view->setCurrentIndex(index.siblingAtColumn(1));
}

void AppController::handle_set_sort_rule_requested()
{
    auto* playlist_controller = playlist_controller_.get();
    auto* view_model          = playlist_controller->view_model();
    WSortTypeSetDialog dialog;
    dialog.set_text(view_model->dsl_source()); // 预填当前 DSL(便于编辑既有规则)
    if (dialog.exec() == QDialog::Accepted) {
        view_model->set_sort_expression(dialog.get_text());
        if (!view_model->dsl_error().isEmpty()) {
            QMessageBox::warning(&dialog, tr("Sort Rule Error"), view_model->dsl_error());
        }
    }
}

void AppController::handle_show_about_messagebox()
{
    // 不要设置父组件, 否则会嵌入到主页面
    AboutInfoDialog* about = new AboutInfoDialog(main_window_.get());
    about->show();
    about->activateWindow();
    about->setAttribute(Qt::WA_DeleteOnClose);
}

void AppController::handle_show_desktop_lyrics_requested()
{
    auto* desktop_lyrics = main_window_->desktop_lyrics_widget();
    if (desktop_lyrics) {
        configure_desktop_lyrics_window_relation();
        desktop_lyrics->show();
    }
}

void AppController::configure_desktop_lyrics_window_relation()
{
    auto* desktop_lyrics = main_window_ ? main_window_->desktop_lyrics_widget() : nullptr;
    if (!desktop_lyrics) {
        return;
    }

    if (desktop_lyrics->parentWidget() != nullptr) {
        desktop_lyrics->setParent(nullptr);
    }
}

void AppController::initialize_commands()
{
    command_service_      = std::make_unique<wusic::commands::CommandService>(this);
    shortcuts_controller_ = std::make_unique<ShortcutsController>(command_service_.get(), this);
    command_service_->set_default_host(main_window_.get());
    panel_coordinator_->set_shortcuts_controller(shortcuts_controller_.get());

    // 组件自注册: 每个组件只声明自己的命令, 组合根只负责把它们收集起来
    QVector<wusic::commands::ICommandContributor*> contributors;
    contributors.push_back(playback_controller_);
    contributors.push_back(playlist_controller_.get());
    contributors.push_back(main_window_.get());
    contributors.push_back(panel_coordinator_.get());
    contributors.push_back(playback_service_.get());
    for (wusic::commands::ICommandContributor* contributor : contributors) {
        command_service_->add_contributor(*contributor);
    }
    command_service_->seal();
    shortcuts_controller_->reload();
    logger->debug("[COMMAND] {} commands registered", command_service_->specs().size());
}

void AppController::initialize_config()
{
    ConfigManager& cm = ConfigManager::get_instance();
    if (playback_controller_) {
        cm.register_module(playback_controller_);
        logger->debug("[CONFIG] register playback controller");
    }
    if (playlist_controller_) {
        cm.register_module(playlist_controller_.get());
        logger->debug("[CONFIG] register playlist controller");
    }
    if (plugin_controller_) {
        cm.register_module(plugin_controller_.get());
        logger->debug("[CONFIG] register plugin controller");
    }
    cm.register_module(&ThemeManager::instance());
    logger->debug("[CONFIG] register theme manager");
    if (main_window_) {
        cm.register_module(main_window_.get());
        logger->debug("[CONFIG] register main window");
        if (main_window_->song_table_view()) {
            cm.register_module(main_window_->song_table_view());
            logger->debug("[CONFIG] register song table view");
        }
        if (main_window_->library_browser()) {
            cm.register_module(main_window_->library_browser());
            logger->debug("[CONFIG] register library browser");
        }
        if (main_window_->desktop_lyrics_widget()) {
            cm.register_module(main_window_->desktop_lyrics_widget());
            logger->debug("[CONFIG] register desktop lyrics widget");
        }
    }
    if (display_text_service_) {
        cm.register_module(display_text_service_.get());
        logger->debug("[CONFIG] register display text service");
    }
    if (command_service_) {
        cm.register_module(command_service_.get());
        logger->debug("[CONFIG] register shortcuts controller");
    }
    cm.load_all();

    // 主题应用放在组合根完成内建主题/插件注册与插件路径恢复之后,
    // 避免启动早期解析到尚未注册的内建主题或外部主题插件;
    // 配置中的主题不可用时回退内建主题, 无内建主题时保持当前样式。
    if (!ThemeManager::instance().apply_stored_theme()) {
        logger->warn("[THEME] failed to apply configured theme; keeping current style");
    }

    // misc: dependent data from other module,
    // but not sufficient to create interfaces seprately
    // current:
    //      WControlBar -> m_btn_mode->icon
    main_window_->control_bar_widget()->set_play_mode(playlist_controller_->play_mode());
}

void AppController::save_config()
{
    if (!main_window_) {
        return;
    }

    if (has_saved_config_on_exit_) {
        return;
    }
    has_saved_config_on_exit_ = true;

    ConfigManager& cm         = ConfigManager::get_instance();
    panel_coordinator_->save_panel_configs();
    cm.save_all();
    logger->info("save config");
}

void AppController::setup_status_bar_connections()
{
    status_bar_controller_->register_item("play_state");
    connect(playback_controller_, &PlaybackController::sgn_playback_state_changed, this,
            [this](PlayingState state) {
                QString hint = "";
                switch (state) {
                case PlayingState::Pause:
                    hint = tr("PAUSE");
                    break;
                case PlayingState::Playing:
                    hint = tr("PLAYING");
                    break;
                case PlayingState::Stop:
                    hint = tr("STOP");
                    break;
                }
                status_bar_controller_->update_item_by_id("play_state", hint);
            });

    // NOTE: 通过sgn_cache_load_finished信号，确保播放列表已经创建完成，防止悬垂引用
    connect(
        playlist_controller_.get(), &PlaylistController::sgn_cache_load_finished, this,
        [this]() {
            // 播放列表可能为空(如删除最后一个列表),需空指针保护
            auto show_track_count = [this]() {
                const auto pl = playlist_controller_->current_playlist();
                const QString tracks =
                    pl ? QString("%1 %2").arg(pl->track_count()).arg(tr("track(s)"))
                       : tr("0 track");
                status_bar_controller_->update_item_by_id("playlist_track_num", tracks);
            };
            {
                const auto pl = playlist_controller_->current_playlist();
                const QString tracks =
                    pl ? QString("%1 %2").arg(pl->track_count()).arg(tr("track(s)"))
                       : tr("0 track");
                status_bar_controller_->register_item("playlist_track_num", tracks);
            }
            // 列表集合变化或当前列表内容变化时刷新状态栏的曲目数
            connect(playlist_controller_.get(), &PlaylistController::sgn_playlist_set_changed, this,
                    show_track_count);
            connect(playlist_controller_.get(), &PlaylistController::sgn_playlist_content_changed,
                    this, [this, show_track_count](const PlaylistId& pid) {
                        if (playlist_controller_ &&
                            pid == playlist_controller_->current_playlist_id()) {
                            show_track_count();
                        }
                    });
            connect(main_window_->playlist_tree_widget(), &PlaylistTreeWidget::sgn_switch_playlist,
                    this, show_track_count);
        },
        Qt::SingleShotConnection);
}

void AppController::apply_display_text(const QString& text)
{
    const QString title = text.trimmed().isEmpty() ? DisplayTextService::application_title() : text;
    if (main_window_) {
        main_window_->setWindowTitle(title);
    }
    if (sys_tray_ != nullptr) {
        sys_tray_->setToolTip(title);
    }
    logger->debug("[DISPLAY] title/tooltip = '{}'", title.toStdString());
}

void AppController::initialize_sys_tray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return;
    }
    sys_tray_ = new QSystemTrayIcon(main_window_.get());
    sys_tray_->setIcon(QIcon(":icons/main.ico"));
    sys_tray_->setToolTip(DisplayTextService::application_title());

    // 仅在启动时做主题检测, 启动后将不会响应主题变化
    bool is_dark_mode =
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#else // 暂时不做低版本兼容
        false;
#endif

    QMenu* menu         = new QMenu(main_window_.get());
    QAction* play_pause = new QAction(tr("Play/Pause"), menu);
    play_pause->setIcon(QIcon(utils::icon::colored_icon_path("play", is_dark_mode)));
    QAction* stop = new QAction(tr("Stop"), menu);
    stop->setIcon(QIcon(QIcon(utils::icon::colored_icon_path("stop", is_dark_mode))));
    QAction* mute = new QAction(tr("Mute"), menu);
    mute->setCheckable(true);
    QAction* next = new QAction(tr("Next"), menu);
    next->setIcon(QIcon(QIcon(utils::icon::colored_icon_path("next", is_dark_mode))));
    QAction* prev = new QAction(tr("Previous"), menu);
    prev->setIcon(QIcon(QIcon(utils::icon::colored_icon_path("prev", is_dark_mode))));
    QAction* show_hide = new QAction(tr("Show/Hide"), menu);
    show_hide->setIcon(QIcon(QIcon(utils::icon::colored_icon_path("minimum", is_dark_mode))));
    QAction* exit = new QAction(tr("Exit"), menu);
    exit->setIcon(QIcon(QIcon(utils::icon::general_icon_path("exit"))));

    menu->addAction(play_pause);
    menu->addAction(stop);
    menu->addAction(mute);
    menu->addAction(next);
    menu->addAction(prev);
    menu->addSeparator();
    menu->addAction(show_hide);
    menu->addSeparator();
    menu->addAction(exit);

    sys_tray_->show();
    sys_tray_->setContextMenu(menu);

    // 图标跟随播放状态, 而不是在触发时手工翻转(状态才是事实源)
    const QPointer<QAction> play_pause_action = play_pause;
    const auto sync_play_pause                = [this, play_pause_action, is_dark_mode]() {
        if (play_pause_action.isNull()) {
            return;
        }
        const bool playing = this->playback_controller_->state() == PlayingState::Playing;
        play_pause_action->setIcon(
            QIcon(utils::icon::colored_icon_path(playing ? "pause" : "play", is_dark_mode)));
    };
    sync_play_pause();
    connect(playback_controller_, &PlaybackController::sgn_playback_state_changed, this,
            [sync_play_pause](PlayingState) { sync_play_pause(); });

    auto func_play_pause = [this]() { this->playback_controller_->toggle_play_pause(); };

    auto func_show_hide  = [this, show_hide, is_dark_mode]() {
        if (this->main_window_->isVisible()) {
            this->main_window_->hide();
            show_hide->setIcon(QIcon(utils::icon::colored_icon_path("maximum", is_dark_mode)));
        } else {
            this->main_window_->show();
            show_hide->setIcon(QIcon(utils::icon::colored_icon_path("minimum", is_dark_mode)));
        }
    };

    connect(play_pause, &QAction::triggered, this, func_play_pause);
    connect(sys_tray_, &QSystemTrayIcon::activated, this,
            [this, func_play_pause](QSystemTrayIcon::ActivationReason reason) {
                switch (reason) {
                case QSystemTrayIcon::Unknown:
                    break;
                case QSystemTrayIcon::Context: // setup by QSystemTrayIcon::setContextMenu()
                    break;
                case QSystemTrayIcon::DoubleClick:
                    break;
                case QSystemTrayIcon::Trigger:
                    if (this->main_window_->isVisible()) {
                        this->main_window_->hide();
                    } else {
                        this->main_window_->show();
                    }
                    break;
                case QSystemTrayIcon::MiddleClick:
                    func_play_pause();
                    break;
                }
            });
    connect(stop, &QAction::triggered, this, [this]() { this->playback_controller_->stop(); });
    // 值捕获 mute: lambda 在点击时才执行, 引用捕获会悬垂
    // 生命周期由 QObject 树 (menu->main_window) 保证, 值捕获安全
    connect(mute, &QAction::triggered, this, [this, mute]() {
        this->playback_controller_->flip_mute();
        mute->setChecked(this->playback_controller_->is_mute());
    });
    connect(next, &QAction::triggered, this,
            [this]() { this->playback_service_->play_next_request(); });
    connect(prev, &QAction::triggered, this,
            [this]() { this->playback_service_->play_prev_request(); });
    connect(show_hide, &QAction::triggered, this, func_show_hide);
    connect(exit, &QAction::triggered, this, [this]() { main_window_->quit_application(); });
    // todo: 接受事件总线事件, 并在系统托盘处显示临时信息
}
