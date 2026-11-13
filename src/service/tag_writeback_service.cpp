#include "service/tag_writeback_service.h"

#include "app_context.h"
#include "controller/playback_controller.h"
#include "controller/playlist_controller.h"
#include "core/utils/audio.hpp"
#include "core/utils/media_file.hpp"
#include "core/utils/meta.hpp"
#include "core/utils/path.hpp"
#include "model/library/library_manager.h"
#include "model/playlist/playlist_manager.h"
#include "model/playlist/playlist_view_model.h"
#include "view/main_window.h"
#include "view/side_panel/side_panel.h"
#include "view/tag_edit_widget/tag_edit_widget.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QThread>

#include <cassert>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("tag_writeback", {"console", "gui"});

QString origin_name(TagWritebackService::WriteOrigin origin)
{
    switch (origin) {
    case TagWritebackService::WriteOrigin::PropertyPanel:
        return QStringLiteral("property");
    case TagWritebackService::WriteOrigin::LyricsPanel:
        return QStringLiteral("lyrics");
    case TagWritebackService::WriteOrigin::Batch:
        return QStringLiteral("batch");
    }
    return QStringLiteral("property");
}

/// 把 delta 投影到内存元数据(提交被推迟时让 UI 立刻显示草稿值)
void apply_delta_to_meta(TrackMetaData& meta, const QMap<QString, QStringList>& delta)
{
    auto first = [&delta](const char* key) -> QString {
        const QStringList values = delta.value(QString::fromLatin1(key));
        return values.isEmpty() ? QString() : values.first();
    };
    if (delta.contains(QStringLiteral("TITLE"))) {
        meta.title = first("TITLE");
    }
    if (delta.contains(QStringLiteral("ARTIST"))) {
        meta.artist = first("ARTIST");
    }
    if (delta.contains(QStringLiteral("ALBUM"))) {
        meta.album = first("ALBUM");
    }
    if (delta.contains(QStringLiteral("ALBUMARTIST"))) {
        meta.album_artist = first("ALBUMARTIST");
    }
    if (delta.contains(QStringLiteral("GENRE"))) {
        meta.genre = first("GENRE");
    }
    if (delta.contains(QStringLiteral("COMPOSER"))) {
        meta.composer = first("COMPOSER");
    }
    if (delta.contains(QStringLiteral("LYRICS"))) {
        meta.lyrics = first("LYRICS");
    }
    if (delta.contains(QStringLiteral("COMMENT"))) {
        meta.comment = first("COMMENT");
    }
}
} // namespace

TagWritebackService::TagWritebackService(AppContext& ctx, QObject* parent) :
    QObject(parent), ctx_(ctx)
{
    this->playlist_ctl_     = this->ctx_.playlist_controller;
    this->playback_ctl_     = this->ctx_.playback_controller;
    this->playlist_manager_ = this->ctx_.playlist_manager;
    this->main_window_      = this->ctx_.main_window;
    this->library_manager_  = this->ctx_.library_manager;
    assert(playlist_ctl_ && playback_ctl_ && playlist_manager_ && main_window_);
}

// ============================================================================
// 属性面板入口
// ============================================================================

void TagWritebackService::request_track_property(EntryId tid,
                                                 [[maybe_unused]] const QString& filepath,
                                                 TrackMetaData meta)
{
    if (tag_edit_widget_) {
        tag_edit_widget_->close();
    }
    tag_edit_widget_ = new TagEditWidget(std::move(meta), tid);

    connect(
        tag_edit_widget_, &TagEditWidget::sgn_save_tags, this,
        [this](const QMap<QString, QStringList>& tags, EntryId changed_tid) {
            QString target_filepath;
            auto playlist =
                playlist_ctl_->find_playlist_by_id(playlist_ctl_->current_playlist_id());
            if (playlist) {
                const Track* track = playlist->find_track_by_id(changed_tid);
                if (track) {
                    target_filepath = track->filepath;
                }
            }
            if (target_filepath.isEmpty()) {
                target_filepath = playlist_ctl_->current_metadata().filepath;
            }
            if (target_filepath.isEmpty()) {
                emit sgn_write_failed(QString(), tr("Unable to locate current audio file."));
                return;
            }
            submit(target_filepath, tags, WriteOrigin::PropertyPanel);
        },
        static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));

    tag_edit_widget_->setAttribute(Qt::WA_DeleteOnClose);
    tag_edit_widget_->show();
}

// ============================================================================
// 提交
// ============================================================================

void TagWritebackService::submit(const QString& filepath, const QMap<QString, QStringList>& delta,
                                 WriteOrigin origin)
{
    if (delta.isEmpty() || filepath.isEmpty()) {
        return;
    }
    const QString norm = utils::path::normalize_path(filepath);
    const QFileInfo fi(norm);
    if (!fi.exists() || !fi.isFile()) {
        emit sgn_write_failed(norm, tr("File does not exist."));
        return;
    }

    PendingEdit edit;
    edit.path   = norm;
    edit.delta  = delta;
    edit.origin = origin_name(origin);
    if (!store_.contains(norm)) {
        edit.base_size  = fi.size();
        edit.base_mtime = fi.lastModified().toSecsSinceEpoch();
    }
    store_.upsert(edit);
    store_.save();

    // 立即把草稿值反映到 UI(journal 已落盘; 若提交被推迟仍可见)
    const QSet<QString> changed = utils::meta::properties_for_tag_keys(delta.keys());
    if (!changed.isEmpty()) {
        converge(norm, projected_meta(norm, store_.find(norm).delta), changed);
    }

    enqueue_commit(norm);
}

bool TagWritebackService::has_pending() const
{
    return store_.size() > 0;
}

QStringList TagWritebackService::pending_paths() const
{
    QStringList out;
    for (const auto& e : store_.entries()) {
        out << e.path;
    }
    out.sort();
    return out;
}

void TagWritebackService::enqueue_commit(const QString& normalized_path)
{
    if (!commit_queue_.contains(normalized_path)) {
        commit_queue_.enqueue(normalized_path);
    }
    dispatch_next();
}

void TagWritebackService::dispatch_next()
{
    if (commit_busy_ || commit_queue_.isEmpty()) {
        return;
    }
    const QString norm     = commit_queue_.dequeue();
    const PendingEdit edit = store_.find(norm);
    if (edit.is_null()) {
        dispatch_next();
        return;
    }

    // 退化路径 1: 该文件正被解码器持有且平台允许 rename → 直接尝试原子替换(零中断)
    // 退化路径 2: commit 失败且文件仍被持有 → 释放解码器后重试
    commit_busy_ = true;

    QPointer<TagWritebackService> self(this);
    QObject* host                          = QCoreApplication::instance();
    const QMap<QString, QStringList> delta = edit.delta;

    QThread* worker                        = QThread::create([self, host, norm, delta]() {
        QString error;
        bool ok = utils::media_file::preflight_write(norm, &error);
        if (ok) {
            ok = utils::media_file::commit_delta(norm, delta, &error);
        }
        if (host == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            host,
            [self, norm, delta, ok, error]() {
                if (!self) {
                    return;
                }
                self->handle_commit_finished(norm, delta, ok, error);
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void TagWritebackService::handle_commit_finished(const QString& normalized_path,
                                                 const QMap<QString, QStringList>& committed_delta,
                                                 bool ok, const QString& error)
{
    commit_busy_                = false;
    const QSet<QString> changed = utils::meta::properties_for_tag_keys(committed_delta.keys());

    if (ok) {
        // 合并窗口内新增的修改: delta 完全相同才可移除
        const PendingEdit current = store_.find(normalized_path);
        const bool same           = !current.is_null() && current.delta == committed_delta;
        if (same) {
            store_.remove(normalized_path);
            store_.save();
        }

        TrackMetaData refreshed =
            utils::audio::format(utils::audio::parse_to_local_meta(normalized_path));
        converge(normalized_path, refreshed, changed);
        emit sgn_write_finished(normalized_path);
        logger->info("[TAG] committed '{}'", normalized_path.toStdString());

        if (!same) {
            enqueue_commit(normalized_path); // 期间又有新改动
        }
    } else if (playback_ctl_ != nullptr && playback_ctl_->holds_file(normalized_path) &&
               reload_states_.value(normalized_path).pending == false) {
        // 退化: 释放解码器后重试(设备保持运行, 靠 ring buffer 续流)
        ReloadState state;
        state.position_ms = playback_ctl_->position();
        state.resume      = (playback_ctl_->state() == PlayingState::Playing);
        state.pending     = true;
        reload_states_.insert(normalized_path, state);

        logger->info("[TAG] release decoder to commit '{}'", normalized_path.toStdString());
        playback_ctl_->release_held_file();
        enqueue_commit(normalized_path);
        return;
    } else {
        // 保留 journal, 等下一个安全点(切歌/停止/退出)重试
        emit sgn_write_deferred(normalized_path, error);
        logger->warn("[TAG] deferred '{}': {}", normalized_path.toStdString(), error.toStdString());
        if (reload_states_.contains(normalized_path)) {
            // 释放后仍失败: 立刻恢复播放, 不留下"停着不动"的状态
            const ReloadState state = reload_states_.take(normalized_path);
            playback_ctl_->reload_file(normalized_path, state.position_ms, state.resume);
        }
        emit sgn_write_failed(normalized_path, error);
    }

    // 提交完成(成功或失败)后恢复播放
    if (reload_states_.contains(normalized_path)) {
        const ReloadState state = reload_states_.take(normalized_path);
        if (!playback_ctl_->holds_file(normalized_path)) {
            playback_ctl_->reload_file(normalized_path, state.position_ms, state.resume);
        }
    }

    dispatch_next();
}

void TagWritebackService::flush_all(int timeout_ms)
{
    QElapsedTimer timer;
    timer.start();
    const QStringList paths = pending_paths();
    for (const QString& path : paths) {
        if (timer.elapsed() > timeout_ms) {
            logger->warn("[TAG] flush timeout with {} pending", store_.size());
            break;
        }
        enqueue_commit(path);
    }
    // 等待队列排空(提交在 worker 线程, 用事件循环推进结果回调)
    while ((commit_busy_ || !commit_queue_.isEmpty()) && timer.elapsed() < timeout_ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
}

void TagWritebackService::recover_after_crash()
{
    store_.set_file_path(PendingTagStore::default_file_path());
    store_.load();

    QStringList staging_dirs;
    if (library_manager_ != nullptr) {
        staging_dirs = library_manager_->watched_folders();
    }

    const auto entries = store_.entries();
    for (const auto& edit : entries) {
        // 1) 未提交修改一律丢弃(异常退出), 只清理可能残留的 staging
        QFile::remove(utils::media_file::staging_path_for(edit.path));
        // 2) 按文件真实元数据重同步库/缓存(内存中可能残留草稿值)
        if (QFileInfo::exists(edit.path)) {
            const TrackMetaData refreshed =
                utils::audio::format(utils::audio::parse_to_local_meta(edit.path));
            converge(edit.path, refreshed, {});
        }
    }
    store_.clear();
    store_.save();

    const int removed = utils::media_file::sweep_staging(staging_dirs);
    if (removed > 0) {
        logger->info("[TAG] swept {} leftover staging file(s)", removed);
    }
    if (!entries.isEmpty()) {
        logger->info("[TAG] discarded {} uncommitted edit(s) from previous session",
                     static_cast<int>(entries.size()));
    }
}

// ============================================================================
// 状态收敛
// ============================================================================

void TagWritebackService::converge(const QString& normalized_path, const TrackMetaData& refreshed,
                                   const QSet<QString>& changed_properties)
{
    // 播放列表: 内存条目 + 缓存, 并按改动字段分档刷新视图
    const auto all_playlists = playlist_ctl_->playlists();
    for (const auto& playlist : all_playlists) {
        if (!playlist) {
            continue;
        }
        QVector<EntryId> ids;
        for (const auto& track : playlist->get_tracks()) {
            if (utils::path::normalize_path(track.filepath) == normalized_path) {
                ids.push_back(track.entry_id);
            }
        }
        if (ids.isEmpty()) {
            continue;
        }
        bool changed = false;
        for (const EntryId& id : ids) {
            if (playlist->update_track_meta(id, refreshed)) {
                changed = true;
            }
        }
        if (changed && playlist_manager_ != nullptr && playlist_manager_->repo_ != nullptr) {
            playlist_manager_->repo_->save_list_to_cache(playlist);
        }
        if (auto* model = playlist_ctl_->view_model()) {
            model->on_meta_updated(ids, changed_properties);
        }
    }

    // 库数据库: 同一 TrackId 就地更新
    if (library_manager_ != nullptr) {
        library_manager_->on_file_rewritten(normalized_path, refreshed);
    }

    // 侧栏: 当前曲目
    if (playback_ctl_->holds_file(normalized_path) ||
        utils::path::normalize_path(playlist_ctl_->current_metadata().filepath) ==
            normalized_path) {
        if (auto* side_panel = main_window_ ? main_window_->side_panel() : nullptr) {
            side_panel->load_lyrics(refreshed);
            side_panel->load_meta_data(refreshed);
        }
    }

    emit sgn_meta_updated(normalized_path, refreshed, changed_properties);
}

TrackMetaData TagWritebackService::projected_meta(const QString& normalized_path,
                                                  const QMap<QString, QStringList>& delta) const
{
    TrackMetaData meta = utils::audio::format(utils::audio::parse_to_local_meta(normalized_path));
    apply_delta_to_meta(meta, delta);
    return utils::audio::format(meta);
}
