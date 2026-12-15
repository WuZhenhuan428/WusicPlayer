#pragma once

#include "model/playlist/playlist.h"

#include <QObject>
#include <QString>
#include <QUuid>
#include <QVector>

#include <memory>
#include <utility>

class PlaylistRepo : public QObject
{
    Q_OBJECT
public:
    /// cache_dir 为空时使用 <AppDataLocation>/playlists; 测试可注入仓库内的 temp 目录
    explicit PlaylistRepo(QObject* parent = nullptr, const QString& cache_dir = {});
    ~PlaylistRepo() override                     = default;

    PlaylistRepo(const PlaylistRepo&)            = delete;
    PlaylistRepo& operator=(const PlaylistRepo&) = delete;
    PlaylistRepo(PlaylistRepo&&)                 = delete;
    PlaylistRepo& operator=(PlaylistRepo&&)      = delete;

    // Playlist management
public:
    void clear_list();
    PlaylistId create_list();
    PlaylistId load_list(const QString& filepath);
    PlaylistId load_list_batched(const QString& filepath, int batch_size = 500);
    void save_list(const PlaylistId& pid, const QString& dst_path);
    void rename_list(const PlaylistId& pid, const QString& name);
    void remove_list(const PlaylistId& pid);
    void copy_list(const PlaylistId& src);
    // 按给定顺序重排播放列表(拖动排序);缺失 id 保持原位
    void reorder_lists(const QVector<PlaylistId>& ordered_ids);
    std::shared_ptr<Playlist> find_playlist_by_id(const PlaylistId& pid);
    void add_track_to_playlist(const PlaylistId& pid, const QString& filepath);
    void add_tracks_to_playlist(const PlaylistId& pid, const QStringList& filepaths);
    void add_track_object(const PlaylistId& pid, const Track& track);
    void add_track_objects(const PlaylistId& pid, const QVector<Track>& tracks);
    [[nodiscard]] bool empty() const;
    void shrink_unused_list();
    const QVector<std::shared_ptr<Playlist>>& get_lists();

    void save_list_to_cache(const std::shared_ptr<Playlist>& playlist);
    void load_cache();
    void load_cache_async();

signals:
    // 列表集合变化: 新建 / 导入 / 复制 / 删除 / 改名 / 重排
    void sgn_playlist_set_changed();
    // 指定列表的条目集合发生变化: 添加 / 移除 / 合并条目
    void sgn_playlist_content_changed(const PlaylistId& pid);
    void sgn_cache_load_started();
    void sgn_cache_load_finished(int playlist_count);
    void sgn_playlist_load_started(const PlaylistId& pid, int total_count);
    // playlist_batch_loaded
    void playlist_batch_loaded(const PlaylistId& pid, int loaded_count, int total_count);
    void sgn_playlist_load_finished(const PlaylistId& pid);

private:
    [[nodiscard]] QString cache_file_path(const PlaylistId& pid) const;
    // 列表顺序索引: playlists.index(JSON 数组, 只表达顺序, 不作为列表存在性依据)
    [[nodiscard]] QString index_file_path() const;
    [[nodiscard]] QVector<PlaylistId> read_index_file() const;
    void write_index_file() const;
    void load_cache_from_disk();
    [[nodiscard]] QVector<std::pair<std::shared_ptr<Playlist>, bool>>
    load_cache_from_disk_to_vector() const;
    static bool load_json_playlist(const QByteArray& data, const QString& fallback_name,
                                   std::shared_ptr<Playlist>& out_playlist,
                                   bool* out_legacy_format = nullptr);
    static bool write_json_playlist(QIODevice& device, const std::shared_ptr<Playlist>& playlist);

    QVector<std::shared_ptr<Playlist>> list_;
    QString cache_dir_; // <standard app data dir>/playlists
    static constexpr int kSchemaVersion = 1;
};
