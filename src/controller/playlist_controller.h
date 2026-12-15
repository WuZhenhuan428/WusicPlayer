#pragma once
#include "core/command/command_contributor.h"
#include "core/config_manager/i_configurable.h"
#include "core/types.h"
#include "model/playlist/playlist_manager.h"

#include <QByteArray>
#include <QObject>
#include <QVector>

#include <memory>

class QJsonObject;
class PlaylistInteraction;
class QtPlaylistInteraction;

class PlaylistController : public QObject,
                           public IConfigurable,
                           public wusic::commands::ICommandContributor
{
    Q_OBJECT
public:
    explicit PlaylistController(PlaylistManager* manager, QWidget* dialog_parent = nullptr,
                                QObject* parent = nullptr);
    ~PlaylistController() override;

    PlaylistController(const PlaylistController& copy)            = delete;
    PlaylistController& operator=(const PlaylistController& copy) = delete;
    PlaylistController(PlaylistController&& move)                 = delete;
    PlaylistController& operator=(PlaylistController&& move)      = delete;

    /// 注入交互策略(测试用桩); 非拥有; 传 nullptr 恢复默认 Qt 对话框实现
    void set_interaction(PlaylistInteraction* interaction);

    void import_files(const PlaylistId& pid = PlaylistId());
    void import_dir(const PlaylistId& pid = PlaylistId());

    void create_new_playlist();
    // 弹窗加载 .wcpl; group_by_album=true 时加载后显式切换为按专辑分组(由调用点决定)
    bool load_playlist(bool group_by_album = false);
    // 弹窗重命名(保留)
    void rename_playlist(const PlaylistId& id = PlaylistId());
    // 直接改名(内联编辑提交)
    void rename_playlist(const PlaylistId& id, const QString& new_name);
    void remove_playlist(const PlaylistId& id = PlaylistId());
    void save_playlist(const PlaylistId& id = PlaylistId());
    void copy_playlist(const PlaylistId& id = PlaylistId());

    // ---- ICommandContributor ----
    [[nodiscard]] QVector<wusic::commands::CommandSpec> command_specs() const override;
    void bind_commands(wusic::commands::CommandRegistry& registry) override;
    [[nodiscard]] QWidget* command_host() const override
    {
        return nullptr; // 播放列表命令是全局的
    }

    // 按给定顺序重排播放列表(拖动排序)
    void reorder_playlists(const QVector<PlaylistId>& ordered_ids);
    // 从指定列表移除单条(确认弹窗)
    void remove_track(const PlaylistId& pid, const EntryId& id);
    // 从当前列表移除单条(确认弹窗;便捷重载)
    void remove_track(const EntryId& id);
    // 从指定列表批量移除条目
    void remove_tracks(const PlaylistId& pid, const QVector<EntryId>& ids);
    // 从当前列表批量移除条目(便捷重载)
    void remove_tracks(const QVector<EntryId>& ids);
    // 清理指定列表中的缺失条目
    void remove_missing_tracks(const PlaylistId& pid);
    // 清理当前列表中的缺失条目(便捷重载)
    void remove_missing_tracks();
    // 去除指定列表中的重复条目
    void remove_duplicate_tracks(const PlaylistId& pid);
    // 去除当前列表中的重复条目(便捷重载)
    void remove_duplicate_tracks();
    // 将库曲目(按 TrackId)添加到指定列表;返回成功添加的条目数
    int add_library_tracks(const PlaylistId& pid, const QVector<TrackId>& track_ids);
    // 将 src_pid 列表中的若干条目复制到 dst_pid 列表;返回成功添加的条目数
    int copy_tracks_to_playlist(const PlaylistId& src_pid, const QVector<EntryId>& entry_ids,
                                const PlaylistId& dst_pid);

    [[nodiscard]] auto view_model() const
        -> decltype(std::declval<PlaylistManager*>()->get_view_model());
    // 返回下一/上一曲目的条目身份(EntryId);空表示无曲目可切
    [[nodiscard]] EntryId next_track() const;
    [[nodiscard]] EntryId prev_track() const;
    // 条目身份 → 播放路径(当前播放列表;找不到返回空)
    [[nodiscard]] QString track_file_path(const EntryId& eid) const;
    void play(int queue_index);
    // 在当前播放列表中按路径定位并设置 context(play_track);找到返回 true(供定位同步),
    // 找不到(库直播/外部/不在列表)返回 false。不触发播放,由调用方统一播放。
    bool locate_filepath(const QString& filepath);
    void switch_to_playlist(const PlaylistId& id);

    void set_play_mode(PlayMode mode);
    [[nodiscard]] PlayMode play_mode() const;

    // 全局默认解析策略(设置面板配置;持久化于本模块 config)
    void set_add_file_policy(AddFilePolicy policy);
    [[nodiscard]] AddFilePolicy add_file_policy() const;

    [[nodiscard]] QVector<std::shared_ptr<Playlist>> playlists() const;
    [[nodiscard]] PlaylistId current_playlist_id() const;
    [[nodiscard]] EntryId current_track_id() const;
    [[nodiscard]] TrackMetaData current_metadata() const;
    std::shared_ptr<Playlist> current_playlist();

    std::shared_ptr<Playlist> find_playlist_by_id(PlaylistId pid);

    void set_group_rules(const QVector<SortRule>& rules);
    void set_sort_rules(const QVector<SortRule>& rules);
    [[nodiscard]] QVector<SortRule> group_rules() const;
    [[nodiscard]] QVector<SortRule> sort_rules() const;

    // config S/L interface
    void load_from_json(const QJsonObject& json) override;
    QJsonObject save_to_json() override;
    [[nodiscard]] QString config_sub_key() const override;

    [[nodiscard]] PlaylistId last_playlist_id() const;
    [[nodiscard]] EntryId last_track_id() const;

signals:
    // 列表集合变化: 新建 / 导入 / 复制 / 删除 / 改名 / 重排
    void sgn_playlist_set_changed();
    // 指定列表的条目集合发生变化: 添加 / 移除 / 合并条目
    void sgn_playlist_content_changed(const PlaylistId& pid);
    void sgn_request_play(const QString& path);
    void sgn_cache_load_finished(int code);
    void sgn_play_mode_changed(PlayMode mode);

public slots:
    void load_cache_after_shown();

private:
    // 把全局策略展开为实际生效策略(always_ask 时弹窗询问)
    [[nodiscard]] AddFilePolicy resolve_policy(AddFilePolicy by_operation_default) const;

private:
    PlaylistManager* manager_ = nullptr;
    std::unique_ptr<QtPlaylistInteraction> default_interaction_;
    PlaylistInteraction* interaction_ = nullptr;
    PlaylistId last_playlist_id_;
    EntryId last_track_id_;
};
