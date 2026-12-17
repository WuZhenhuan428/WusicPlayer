#pragma once

#include "core/types.h"

#include "core/command/command_contributor.h"
#include <QObject>
#include <QWidget>

struct AppContext;
class MainWindow;
class ControlBar;
class PlaybackController;
class PlaylistController;

class PlaybackService : public QObject, public wusic::commands::ICommandContributor
{
    Q_OBJECT

public:
    explicit PlaybackService(AppContext& ctx, QObject* parent);

    /**
     * general methods
     * bind(): setup connections (stolen from AppController)
     * start(): prepare resources, setup status
     * shutdown(): save status, disconnect (if need)
     */
    void bind();
    void start();
    void shutdown();

    void play_next_request();
    void play_prev_request();
    bool is_playing();
    void switch_next_play_mode();
    void switch_prev_play_mode();

    // ---- ICommandContributor ----
    [[nodiscard]] QVector<wusic::commands::CommandSpec> command_specs() const override;
    void bind_commands(wusic::commands::CommandRegistry& registry) override;
    [[nodiscard]] QWidget* command_host() const override;

signals:
    void sgn_request_locate_current_track();
    /// 一次播放请求的元数据已就绪(用于窗口标题/托盘提示等展示层)
    void sgn_track_display_meta(const TrackMetaData& meta);

private:
    void play_track_request(const EntryId& eid);
    void handle_play_track_request(const QString& filepath);

private:
    AppContext& ctx_;

    // alias from AppContext
    MainWindow* main_window_          = nullptr;
    ControlBar* control_bar_          = nullptr;
    PlaybackController* playback_ctl_ = nullptr;
    PlaylistController* playlist_ctl_ = nullptr;

    bool locate_on_next_play_request_ = false;
    bool bound_                       = false;
};
