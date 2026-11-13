#include "library_scanner.h"

#include "core/utils/audio.hpp"
#include "core/utils/path.hpp"

#include <QFileInfo>
#include <QSet>

#include <chrono>
#include <filesystem>

namespace fs = std::filesystem;

LibraryScanner::LibraryScanner(QObject* parent) : QObject(parent) {}

namespace
{
// 递归收集根目录下的音频文件(跳过符号链接与权限错误)
void collect_audio_files(const fs::path& dir, QVector<fs::path>& out)
{
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        return;
    }
    const fs::directory_iterator end;
    for (; it != end; it.increment(ec)) {
        if (ec) {
            break;
        }
        const fs::directory_entry& entry = *it;
        std::error_code symlink_ec;
        if (entry.is_symlink(symlink_ec)) {
            continue; // 跳过符号链接,避免循环
        }
        if (entry.is_directory(ec)) {
            collect_audio_files(entry.path(), out);
        } else if (!ec && entry.is_regular_file(ec) && utils::audio::is_audio_file(entry.path())) {
            out.append(entry.path());
        }
    }
}

qint64 file_mtime_secs(const fs::path& p)
{
    std::error_code ec;
    const auto time = fs::last_write_time(p, ec);
    if (ec) {
        return 0;
    }
    return std::chrono::duration_cast<std::chrono::seconds>(time.time_since_epoch()).count();
}

qint64 fs_file_size(const fs::path& p)
{
    std::error_code ec;
    const auto s = fs::file_size(p, ec);
    return ec ? 0 : static_cast<qint64>(s);
}

// 规范化根目录列表
QStringList normalize_roots(const QStringList& roots)
{
    QStringList result;
    for (const auto& root : roots) {
        result.append(utils::path::normalize_path(root));
    }
    return result;
}

// 重命名/移动识别键:大小 + mtime + 后缀一致(重命名通常不改变后缀,借此降低误判)
QString move_key(qint64 size, qint64 mtime, const QString& path)
{
    return QStringLiteral("%1:%2:%3").arg(size).arg(mtime).arg(QFileInfo(path).suffix());
}

// 认领一个尚未被其它新文件占用的旧路径; 无候选时返回空串
QString claim_move_candidate(const QHash<QString, QStringList>& candidates, QSet<QString>& claimed,
                             qint64 size, qint64 mtime, const QString& path)
{
    if (size <= 0 || mtime == 0) {
        return {};
    }
    const auto it = candidates.constFind(move_key(size, mtime, path));
    if (it == candidates.constEnd()) {
        return {};
    }
    // 同名候选优先(移动), 否则取任意候选(重命名); 保证旧路径不会重复认领
    const QString file_name = QFileInfo(path).fileName();
    QString fallback;
    for (const QString& candidate : *it) {
        if (claimed.contains(candidate)) {
            continue;
        }
        if (QFileInfo(candidate).fileName() == file_name) {
            claimed.insert(candidate);
            return candidate;
        }
        if (fallback.isEmpty()) {
            fallback = candidate;
        }
    }
    if (fallback.isEmpty()) {
        return {};
    }
    claimed.insert(fallback);
    return fallback;
}

// 返回覆盖 path 的最长根目录(路径边界匹配);无覆盖返回空串
QString covering_root(const QString& path, const QStringList& roots)
{
    QString best;
    for (const QString& root : roots) {
        if (root.isEmpty() || path.size() <= root.size()) {
            continue;
        }
        if (path.startsWith(root) && path.at(root.size()) == QLatin1Char('/') &&
            root.size() > best.size()) {
            best = root;
        }
    }
    return best;
}

// 在存活条目中找与失效条目同源(size/mtime/后缀一致)的条目,用于合并历史重复数据
QString find_live_candidate(const QHash<QString, QStringList>& live_rows, qint64 size, qint64 mtime,
                            const QString& path)
{
    if (size <= 0 || mtime == 0) {
        return {};
    }
    const auto it = live_rows.constFind(move_key(size, mtime, path));
    if (it == live_rows.constEnd() || it->isEmpty()) {
        return {};
    }
    const QString file_name = QFileInfo(path).fileName();
    for (const QString& candidate : *it) {
        if (QFileInfo(candidate).fileName() == file_name) {
            return candidate; // 同名(纯移动)优先
        }
    }
    return it->first();
}
} // namespace

void LibraryScanner::start_scan(const QStringList& roots, const LibrarySnapshot& snapshot,
                                ScanMode mode)
{
    const QStringList roots_norm = normalize_roots(roots);

    // ---- 阶段 1:收集文件列表(快速,不解析标签;按根统计) ----
    QVector<fs::path> files;
    files.reserve(1024);
    QHash<QString, int> root_file_count;
    for (const auto& root : roots_norm) {
        const auto before = files.size();
        collect_audio_files(utils::audio::to_fs_path(root), files);
        root_file_count[root] = static_cast<int>(files.size() - before);
    }
    const int total = static_cast<int>(files.size());

    // ---- 阶段 1.5a:根目录可用性(独立于曲目缺失) ----
    // 目录不存在/不可读,或本次扫不到音频但库内仍有该根下的曲目(疑似未挂载/挂载点被清空)
    // → 判定为"根目录缺失",该根下曲目不做缺失标记也不删除,等根恢复后再对账。
    QHash<QString, bool> root_missing;
    {
        QHash<QString, int> known_count;
        for (auto it = snapshot.constBegin(); it != snapshot.constEnd(); ++it) {
            const QString root = covering_root(it.key(), roots_norm);
            if (!root.isEmpty()) {
                ++known_count[root];
            }
        }
        for (const QString& root : roots_norm) {
            std::error_code dir_ec;
            const bool is_dir = fs::is_directory(utils::audio::to_fs_path(root), dir_ec);
            const bool missing =
                !is_dir || (root_file_count.value(root) == 0 && known_count.value(root) > 0);
            root_missing.insert(root, missing);
            emit sgn_root_status(root, missing);
        }
    }

    // ---- 阶段 1.5b:缺失检测 + 移动/重命名/重复条目候选索引 ----
    // 缺失条目若与某个新增文件的大小/mtime/后缀一致,视为路径变化(重命名/移动):
    // 沿用原 TrackId 迁移条目,而不是在库里留下旧路径的缺失条目 + 一条新条目。
    // 候选覆盖整个快照(文件可能被移到本次未扫描的目录),缺失标记仍只针对可用扫描根。
    QStringList missing_paths;
    QHash<QString, QStringList> move_candidates;
    QHash<QString, QStringList> live_rows; // 存活条目(仅对账模式:用于合并历史重复数据)
    for (auto it = snapshot.constBegin(); it != snapshot.constEnd(); ++it) {
        const QString& path = it.key();
        if (QFileInfo::exists(path)) {
            if (mode == ScanMode::Reconcile && it->size > 0 && it->mtime != 0) {
                live_rows[move_key(it->size, it->mtime, path)].append(path);
            }
            continue;
        }
        const QString root = covering_root(path, roots_norm);
        if (!root.isEmpty() && !root_missing.value(root)) {
            missing_paths.append(path); // 根目录缺失的条目交给根状态处理,不混用曲目缺失
        }
        if (it->size > 0 && it->mtime != 0) {
            move_candidates[move_key(it->size, it->mtime, path)].append(path);
        }
    }
    QSet<QString> claimed_paths;

    // ---- 阶段 2:分类与标签解析 ----
    QVector<TrackUpdate> batch;
    batch.reserve(512);
    constexpr int batch_size = 512;
    int processed            = 0;
    int skipped_not_audio    = 0;
    int unreadable           = 0;

    for (const auto& file : files) {
        const QString filepath = utils::audio::from_fs_path(file);
        const QString norm     = utils::path::normalize_path(filepath);
        const qint64 size      = fs_file_size(file);
        const qint64 mtime     = file_mtime_secs(file);

        const auto it          = snapshot.constFind(norm);
        // 已标记缺失的文件即使大小/mtime 未变也要重新上报, 否则恢复后标记永远清不掉
        if (it != snapshot.constEnd() && !it->missing && it->size == size && it->mtime == mtime) {
            ++processed; // 未变化,跳过标签解析
            if (processed % 100 == 0) {
                emit sgn_progress(processed, total);
            }
            continue;
        }

        TrackUpdate update;
        update.path    = norm;

        LibraryTrack t = LibraryTrack::from_path(norm);
        if (it != snapshot.constEnd()) {
            update.change = TrackChange::Modified;
            t.track_id    = it->track_id; // 保留既有身份,避免修改后身份漂移
        } else {
            const QString old_path =
                claim_move_candidate(move_candidates, claimed_paths, size, mtime, norm);
            if (old_path.isEmpty()) {
                update.change = TrackChange::Added;
            } else {
                update.change   = TrackChange::Moved;
                update.old_path = old_path;
                t.track_id      = snapshot.value(old_path).track_id;
            }
        }

        t.file_size        = size;
        t.mtime            = mtime;
        TrackMetaData meta = utils::audio::parse_to_local_meta(filepath);
        if (meta.validity == MetaValidity::NotAudio) {
            if (it == snapshot.constEnd()) {
                ++skipped_not_audio; // 明确非音频: 不新增条目
                ++processed;
                continue;
            }
            // 已入库的文件变成非音频(损坏/被替换): 保留条目但标记不可读, 不静默删除
            meta.validity          = MetaValidity::Unreadable;
            meta.unreadable_reason = QStringLiteral("no longer a readable audio container");
        }
        if (meta.validity == MetaValidity::Unreadable) {
            ++unreadable;
        }
        if (!meta.is_valid) {
            meta.title = QFileInfo(filepath).fileName();
        }
        meta          = utils::audio::format(meta);
        t.duration_ms = meta.duration_s * 1000;
        t.meta        = meta;
        update.track  = t;

        batch.append(update);
        if (batch.size() >= batch_size) {
            emit sgn_batch_ready(batch);
            batch.clear();
        }
        ++processed;
        if (processed % 100 == 0) {
            emit sgn_progress(processed, total);
        }
    }

    // ---- 阶段 3:处理缺失文件(快照有、磁盘无、且根目录可用) ----
    // 已被识别为"移动"的旧路径不再处理(其条目已迁移到新路径)
    for (const QString& path : missing_paths) {
        if (claimed_paths.contains(path)) {
            continue;
        }
        TrackUpdate update;
        update.path = path;
        if (mode == ScanMode::Incremental) {
            update.change = TrackChange::Missing;
        } else {
            // 全量对账: 条目失效 → 删除;若库中仍有同源存活条目(历史重复),顺带合并身份
            update.change           = TrackChange::Removed;
            const FileStamp stamp   = snapshot.value(path);
            const QString live_path = find_live_candidate(live_rows, stamp.size, stamp.mtime, path);
            if (!live_path.isEmpty()) {
                update.replacement_id = snapshot.value(live_path).track_id;
            }
        }
        batch.append(update);
        if (batch.size() >= batch_size) {
            emit sgn_batch_ready(batch);
            batch.clear();
        }
    }

    if (!batch.isEmpty()) {
        emit sgn_batch_ready(batch);
    }
    emit sgn_progress(processed, total);
    emit sgn_finished(skipped_not_audio, unreadable);
}
