/*
用于管理播放器会话状态，包括
    1. 当前列表
    2. 当前音轨
    3. 播放模式
*/

#pragma once

#include "core/types.h"

#include <QObject>
#include <QUuid>

class PlaylistContext : public QObject
{
    Q_OBJECT
public:
    explicit PlaylistContext(QObject* parent = nullptr);

public:
    void set_play_mode(PlayMode mode);
    void set_playlist(const PlaylistId& pid);
    void set_play_track(const EntryId& eid);

    [[nodiscard]] const PlaylistId& get_playlist_id() const;
    [[nodiscard]] const EntryId& get_play_track_id() const;
    [[nodiscard]] PlayMode get_play_mode() const;

signals:
    void sgn_current_list_changed(const PlaylistId& pid);
    void sgn_current_track_changed(const EntryId& tid);
    void sgn_current_play_mode_changed(const PlayMode& mode);

private:
    PlaylistId current_playlist_id_;
    EntryId current_track_id_;
    PlayMode mode_;
};

namespace playlist_navigator
{
EntryId next_of_in_order(const QVector<EntryId>& queue, EntryId current);
EntryId next_of_loop(const QVector<EntryId>& queue, EntryId current);
EntryId next_of_out_of_order_track(const QVector<EntryId>& queue, EntryId current);
EntryId next_of_shuffle(const QVector<EntryId>& queue);
EntryId next_of_out_of_order_group(const QVector<EntryId>& queue, EntryId current);

EntryId previous_of_in_order(const QVector<EntryId>& queue, EntryId current);
EntryId previous_of_loop(const QVector<EntryId>& queue, EntryId current);
EntryId previous_of_out_of_order_track(const QVector<EntryId>& queue, EntryId current);
EntryId previous_of_shuffle(const QVector<EntryId>& queue);
EntryId previous_of_out_of_order_group(const QVector<EntryId>& queue, EntryId current);
qsizetype generate_random_index(qsizetype max_index);
}; // namespace playlist_navigator
