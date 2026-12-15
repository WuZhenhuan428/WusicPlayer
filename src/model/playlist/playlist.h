#pragma once

#include "core/types.h"
#include "model/library/library_track.h"

#include <QHash>
#include <QString>
#include <QUuid>
#include <QVector>

#include <functional>
#include <memory>

class Playlist
{
public:
    explicit Playlist(const QString& name = "default");
    Playlist(const Playlist&)            = default;
    Playlist& operator=(const Playlist&) = default;
    Playlist(Playlist&&)                 = default;
    Playlist& operator=(Playlist&&)      = default;
    ~Playlist();

    // Playlist metadata
    [[nodiscard]] PlaylistId id() const;
    [[nodiscard]] QString name() const;
    void set_playlist_name(QString setname);
    void new_uuid();
    void new_uuid(const PlaylistId& pid);
    [[nodiscard]] size_t track_count() const;

    // Modify & Manage
    void clear_list();
    Track add_track(const QString& filepath);
    Track add_track_with_id(const EntryId& eid, const QString& filepath);
    void add_track_object(const Track& track); // 直接加入已构造好的 Track(反序列化用)
    bool update_track_meta(const EntryId& eid, const TrackMetaData& meta);
    bool set_track_missing(const EntryId& eid, bool missing);
    // 用库解析器刷新所有库引用条目(source==library)的元数据/缺失标记;
    // 返回"真正发生变化"的条目数;可选输出发生变化条目的 EntryId 明细,
    // 供订阅者区分"仅缺失状态变化"(可轻量通知)与"元数据变化"(需重建)。
    int refresh_library_tracks(
        const std::function<std::shared_ptr<const LibraryTrack>(const TrackId&)>& resolver,
        QVector<EntryId>* meta_changed_out    = nullptr,
        QVector<EntryId>* missing_changed_out = nullptr);
    // 将路径已在库中的外部条目升级为库引用条目(库变更后调用);返回升级数
    int upgrade_external_tracks(
        const std::function<std::shared_ptr<const LibraryTrack>(const QString& path)>& resolver);
    // 库条目身份合并: 失效条目(全量对账删除的历史重复) → 存活条目;
    // 重映射引用并去掉同一列表内指向同一库曲目的重复条目;返回是否有变化
    bool merge_library_track(const TrackId& from, const TrackId& to);
    // 批量移除条目: 一次遍历/一次重建索引;可选输出实际被删条目的 EntryId 明细
    int remove_tracks(const QVector<EntryId>& eids, QVector<EntryId>* removed_out = nullptr);
    // 删除缺失条目(显式 missing 或文件不存在);可选输出被删条目的 EntryId 明细
    int remove_missing_tracks(QVector<EntryId>* removed_out = nullptr);
    // 去除重复条目(按路径保留首次出现);可选输出被删条目的 EntryId 明细
    int remove_duplicate_tracks(QVector<EntryId>* removed_out = nullptr);
    void remove_track(const EntryId& eid);

    // 非拥有:返回指针生命周期由所属 Playlist 管理,Playlist 未被修改/析构前有效;调用方不得 delete
    [[nodiscard]] const Track* find_track_by_id(const EntryId& eid) const;
    // 按规范化路径查找条目;找不到返回 nullptr
    [[nodiscard]] const Track* find_track_by_filepath(const QString& filepath) const;

    [[nodiscard]] const QVector<Track>& get_tracks() const;

    // status
    [[nodiscard]] bool empty() const;

private:
    void rebuild_index();

    QVector<Track> tracks_;
    QHash<EntryId, qsizetype> track_index_;
    QString name_;
    PlaylistId pid_;
};
