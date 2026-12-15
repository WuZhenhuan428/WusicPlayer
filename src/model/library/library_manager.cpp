#include "model/library/library_manager.h"

#include "core/utils/audio.hpp"
#include "core/utils/path.hpp"

#include <QFileInfo>
#include <QStandardPaths>

#include <chrono>
#include <filesystem>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("library", {"console", "gui"});
} // namespace

LibraryManager::LibraryManager(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<TrackUpdate>("TrackUpdate");
    qRegisterMetaType<QVector<TrackUpdate>>("QVector<TrackUpdate>");

    library_ = std::make_unique<Library>();
    repo_    = std::make_unique<LibraryRepo>();

    // 扫描器移入独立 worker 线程;线程结束时 deleteLater
    scanner_ = new LibraryScanner;
    worker_  = new QThread(this);
    scanner_->moveToThread(worker_);
    connect(worker_, &QThread::finished, scanner_, &QObject::deleteLater);
    worker_->start();

    connect(scanner_, &LibraryScanner::sgn_progress, this, &LibraryManager::sgn_scan_progress);
    connect(scanner_, &LibraryScanner::sgn_root_status, this, &LibraryManager::on_root_status);
    connect(scanner_, &LibraryScanner::sgn_batch_ready, this, &LibraryManager::apply_batch);
    connect(scanner_, &LibraryScanner::sgn_finished, this,
            [this](int skipped_not_audio, int unreadable) {
                last_scan_skipped_not_audio_ = skipped_not_audio;
                last_scan_unreadable_        = unreadable;
                on_scan_finished();
            });

    watcher_ = std::make_unique<LibraryFileWatcher>();
    connect(watcher_.get(), &LibraryFileWatcher::sgn_root_changed, this,
            &LibraryManager::scan_folder);
    connect(watcher_.get(), &LibraryFileWatcher::sgn_reconcile_requested, this,
            &LibraryManager::start_scan);
}

LibraryManager::~LibraryManager()
{
    if (worker_) {
        worker_->quit();
        worker_->wait();
    }
}

bool LibraryManager::initialize(const QString& db_path)
{
    if (!repo_->open(db_path)) {
        logger->warn("[LIBRARY] initialize failed: {}", repo_->last_error());
        return false;
    }
    // 载入既有曲目到内存索引
    const auto all = repo_->load_all_tracks();
    for (const auto& t : all) {
        library_->upsert(t);
    }
    // 恢复被监控目录
    watcher_->set_roots(repo_->watched_folders());
    // 恢复根目录缺失标注(独立于曲目缺失),下次对账时由扫描结果刷新
    missing_roots_.clear();
    for (const QString& root : repo_->missing_roots()) {
        missing_roots_.insert(root);
    }
    return true;
}

void LibraryManager::add_watched_folder(const QString& path)
{
    const QString norm = utils::path::normalize_path(path);
    if (!QFileInfo::exists(norm)) {

        logger->warn("[LIBRARY] add_watched_folder: not exists: {}", norm);
        return;
    }
    repo_->add_watched_folder(norm);
    watcher_->set_roots(repo_->watched_folders());
    scan_folder(norm);
}

void LibraryManager::remove_watched_folder(const QString& path)
{
    const QString norm = utils::path::normalize_path(path);
    repo_->remove_watched_folder(norm);
    missing_roots_.remove(norm);
    watcher_->set_roots(repo_->watched_folders());
    // 注意:不删除该目录下的曲目(播放列表可能仍引用,阶段 3 后由引用关系决定)
}

QStringList LibraryManager::watched_folders() const
{
    return repo_->watched_folders();
}

QStringList LibraryManager::missing_roots() const
{
    QStringList result{missing_roots_.constBegin(), missing_roots_.constEnd()};
    result.sort();
    return result;
}

int LibraryManager::last_scan_removed() const
{
    return last_scan_removed_;
}

int LibraryManager::last_scan_merged() const
{
    return last_scan_merged_;
}

bool LibraryManager::last_scan_reconciled() const
{
    return last_scan_reconciled_;
}

void LibraryManager::on_root_status(const QString& root, bool missing)
{
    const bool was_missing = missing_roots_.contains(root);
    if (was_missing == missing) {
        return;
    }
    if (missing) {
        missing_roots_.insert(root);
        logger->warn("[LIBRARY] watched root unavailable (skip track cleanup): {}", root);
    } else {
        missing_roots_.remove(root);
        logger->info("[LIBRARY] watched root available again: {}", root);
    }
    repo_->set_root_missing(root, missing);
}

std::shared_ptr<const LibraryTrack> LibraryManager::track_by_id(TrackId id) const
{
    return library_->track_by_id(id);
}

std::shared_ptr<const LibraryTrack>
LibraryManager::track_by_path(const QString& normalized_path) const
{
    return library_->track_by_path(normalized_path);
}

const QHash<QString, std::shared_ptr<const LibraryTrack>>& LibraryManager::index() const
{
    return library_->index();
}

int LibraryManager::track_count() const
{
    return library_->track_count();
}

QVector<std::shared_ptr<const LibraryTrack>>
LibraryManager::search(const QString& keyword, SearchQueryMode mode, int limit) const
{
    // SQLite 行 → 值 → 共享引用(避免浏览模型等持有整份副本)
    const QVector<LibraryTrack> rows = repo_->search(keyword, mode, limit);
    QVector<std::shared_ptr<const LibraryTrack>> result;
    result.reserve(rows.size());
    for (const LibraryTrack& t : rows) {
        result.append(std::make_shared<const LibraryTrack>(t));
    }
    return result;
}

void LibraryManager::on_file_rewritten(const QString& normalized_path, const TrackMetaData& meta)
{
    if (!library_ || normalized_path.isEmpty()) {
        return;
    }
    const auto current = library_->track_by_path(normalized_path);
    if (!current) {
        return; // 不在库中(外部条目), 无需更新库
    }
    LibraryTrack updated = *current;
    const QFileInfo fi(normalized_path);
    updated.file_size = fi.size();
    // mtime(秒): 与扫描器口径一致
    std::error_code ec;
    const auto ftime =
        std::filesystem::last_write_time(utils::audio::to_fs_path(normalized_path), ec);
    updated.mtime =
        ec ? 0 : std::chrono::duration_cast<std::chrono::seconds>(ftime.time_since_epoch()).count();
    updated.meta        = meta;
    updated.duration_ms = meta.duration_s * 1000;

    library_->upsert(updated);
    if (repo_) {
        repo_->upsert_track(updated);
    }
}

void LibraryManager::start_scan()
{
    request_scan({}, true, ScanMode::Reconcile);
}

void LibraryManager::scan_folder(const QString& path)
{
    request_scan({utils::path::normalize_path(path)}, false, ScanMode::Incremental);
}

void LibraryManager::request_scan(const QStringList& roots, bool all_roots, ScanMode mode)
{
    pending_scan_all_roots_ = pending_scan_all_roots_ || all_roots;
    if (mode == ScanMode::Reconcile) {
        pending_scan_mode_ = ScanMode::Reconcile; // 合并请求取更强的模式
    }
    for (const QString& root : roots) {
        const QString norm = utils::path::normalize_path(root);
        if (!pending_scan_roots_.contains(norm)) {
            pending_scan_roots_.append(norm);
        }
    }
    if (!scan_running_) {
        dispatch_scan();
    }
}

void LibraryManager::dispatch_scan()
{
    QStringList roots;
    if (pending_scan_all_roots_) {
        roots = repo_->watched_folders();
    } else {
        roots = pending_scan_roots_;
    }
    const ScanMode mode     = pending_scan_mode_;
    pending_scan_all_roots_ = false;
    pending_scan_mode_      = ScanMode::Incremental;
    pending_scan_roots_.clear();

    // 快照必须在一轮扫描真正开始时采集(上一轮结果已落库)。若允许扫描并行,
    // 后一轮会拿到过期快照,把未变化的文件当"新增"重写条目,导致 TrackId 漂移。
    scan_running_      = true;
    running_scan_mode_ = mode;
    if (mode == ScanMode::Reconcile) {
        last_scan_removed_ = 0; // 统计只描述最近一次全量对账(增量扫描不会清理)
        last_scan_merged_  = 0;
    }
    const LibrarySnapshot snapshot = make_snapshot();
    LibraryScanner* scanner        = scanner_;
    QMetaObject::invokeMethod(
        scanner,
        [roots, snapshot, scanner, mode]() {
            try {
                scanner->start_scan(roots, snapshot, mode);
            } catch (const std::exception& e) {
                logger->error("[LIBRARY] scan aborted by exception: {}", e.what());
                emit scanner->sgn_finished(0, 0);
            } catch (...) {
                logger->error("[LIBRARY] scan aborted by unknown exception");
                emit scanner->sgn_finished(0, 0);
            }
        },
        Qt::QueuedConnection);
}

void LibraryManager::apply_batch(const QVector<TrackUpdate>& batch)
{
    QStringList removed_paths;
    QVector<QPair<TrackId, TrackId>> merges;

    for (const auto& update : batch) {
        switch (update.change) {
        case TrackChange::Added:
        case TrackChange::Modified: {
            // 仅有内容变化才算"变化": 扫描器在文件 mtime/size 变化时就会上报,
            // 但元数据可能解析结果完全相同(如仅 touch 文件), 此时不应惊动订阅者。
            const auto cur          = library_->track_by_path(update.track.filepath);
            const bool meta_changed = (!cur || !(cur->meta == update.track.meta));
            const bool was_missing  = (cur && cur->missing);
            library_->upsert(update.track);
            repo_->upsert_track(update.track);
            if (meta_changed || was_missing) {
                ++scan_change_count_;
            }
            break;
        }
        case TrackChange::Moved: {
            // 路径变化(重命名/移动): 沿用原身份, 旧路径条目从内存与数据库一并删除
            library_->remove_by_path(update.old_path);
            library_->upsert(update.track);
            if (!repo_->move_track(update.old_path, update.track)) {
                logger->warn("[LIBRARY] move_track failed: {} -> {}", update.old_path,
                             update.track.filepath);
            }
            ++scan_change_count_;
            break;
        }
        case TrackChange::Removed: {
            // 全量对账: 条目失效 → 从内存与数据库删除;若同源存活条目存在则合并身份
            const auto cur           = library_->track_by_path(update.path);
            const TrackId removed_id = cur ? cur->track_id : TrackId();
            library_->remove_by_path(update.path);
            removed_paths.append(update.path);
            if (!removed_id.is_null() && !update.replacement_id.is_null()) {
                merges.append(qMakePair(removed_id, update.replacement_id));
            }
            ++scan_change_count_;
            break;
        }
        case TrackChange::Missing: {
            // 缺失文件会在每次扫描中重复上报 → 仅当缺失状态真正翻转时计数
            const auto cur = library_->track_by_path(update.path);
            if (cur && !cur->missing) {
                library_->mark_missing(update.path, true);
                repo_->mark_missing(update.path, true);
                ++scan_change_count_;
            }
            break;
        }
        }
    }

    if (!removed_paths.isEmpty()) {
        if (repo_->remove_tracks(removed_paths)) {
            last_scan_removed_ += static_cast<int>(removed_paths.size());
        } else {
            logger->warn("[LIBRARY] remove_tracks failed: {}", repo_->last_error());
        }
    }
    for (const auto& [from, to] : merges) {
        last_scan_merged_++;
        emit sgn_track_merged(from, to);
    }
}

void LibraryManager::on_scan_finished()
{
    scan_running_         = false;
    last_scan_reconciled_ = (running_scan_mode_ == ScanMode::Reconcile);
    running_scan_mode_    = ScanMode::Incremental;
    emit sgn_scan_finished();
    // 无真实变化时不广播: 避免订阅者(播放列表/浏览视图)做无意义的全量重建
    if (scan_change_count_ > 0) {
        scan_change_count_ = 0;
        emit sgn_library_changed();
    }
    // 扫描期间累积的请求(目录变更/定时对账):此时结果已落库,可用最新快照续跑
    if (!scan_running_ && (pending_scan_all_roots_ || !pending_scan_roots_.isEmpty())) {
        dispatch_scan();
    }
}

int LibraryManager::last_scan_skipped_not_audio() const
{
    return last_scan_skipped_not_audio_;
}

int LibraryManager::last_scan_unreadable() const
{
    return last_scan_unreadable_;
}

LibrarySnapshot LibraryManager::make_snapshot() const
{
    LibrarySnapshot snap;
    const auto& idx = library_->index();
    for (auto it = idx.constBegin(); it != idx.constEnd(); ++it) {
        const auto& t = it.value();
        snap.insert(t->filepath, FileStamp{t->file_size, t->mtime, t->track_id, t->missing});
    }
    return snap;
}
