#pragma once

#include "core/search_types.h"
#include "model/library/library.h"
#include "model/library/library_file_watcher.h"
#include "model/library/library_repo.h"
#include "model/library/library_scanner.h"
#include "model/library/library_track.h"

#include <QObject>
#include <QSet>
#include <QThread>

#include <memory>

/**
 * @brief 音乐库门面:根目录管理、扫描调度、内存/SQLite 同步、对外信号。
 *
 * 只读查询走内存索引;搜索走 FTS5;扫描在 worker 线程执行(Scanner 不碰数据库)。
 */
class LibraryManager : public QObject
{
    Q_OBJECT
public:
    explicit LibraryManager(QObject* parent = nullptr);
    ~LibraryManager() override;

    LibraryManager(const LibraryManager&)            = delete;
    LibraryManager& operator=(const LibraryManager&) = delete;
    LibraryManager(LibraryManager&&)                 = delete;
    LibraryManager& operator=(LibraryManager&&)      = delete;

    // 初始化:打开/创建数据库并载入既有曲目,恢复被监控目录
    bool initialize(const QString& db_path);

    // ---- 根目录 ----
    void add_watched_folder(const QString& path);
    void remove_watched_folder(const QString& path);
    [[nodiscard]] QStringList watched_folders() const;
    // 当前不可用的根目录(目录不存在/疑似未挂载):独立标注,其曲目不做缺失标记或删除
    [[nodiscard]] QStringList missing_roots() const;

    // ---- 只读查询 ----
    // 返回共享引用(权威副本由库持有, 零拷贝); nullptr 表示不存在
    [[nodiscard]] std::shared_ptr<const LibraryTrack> track_by_id(TrackId id) const;
    [[nodiscard]] std::shared_ptr<const LibraryTrack>
    track_by_path(const QString& normalized_path) const;
    // 非拥有:返回内部容器的 const 引用,仅本次调用内有效
    [[nodiscard]] const QHash<QString, std::shared_ptr<const LibraryTrack>>& index() const;
    [[nodiscard]] int track_count() const;
    // FTS5 全文搜索(走 SQLite); 结果以共享引用返回, 避免整份复制
    [[nodiscard]] QVector<std::shared_ptr<const LibraryTrack>>
    search(const QString& keyword, SearchQueryMode mode, int limit = 200) const;

    /**
     * @brief 标签写回成功后的就地更新: 保持 TrackId, 只刷新 size/mtime/元数据。
     *
     * 不发出 sgn_library_changed(那会触发全量刷新); 视图侧由调用方按改动字段分档刷新。
     */
    void on_file_rewritten(const QString& normalized_path, const TrackMetaData& meta);

    // ---- 扫描 ----
    void start_scan();                     // 全量对账(刷新媒体库/启动/定时):整理库并清理失效条目
    void scan_folder(const QString& path); // 单根目录增量扫描(不删除条目)

    // 最近一轮扫描整理结果(用于刷新提示;仅全量对账会产生清理/合并)
    [[nodiscard]] int last_scan_removed() const;
    [[nodiscard]] int last_scan_merged() const;
    [[nodiscard]] bool last_scan_reconciled() const;
    /// 最近一轮扫描跳过的"明确非音频"文件数
    [[nodiscard]] int last_scan_skipped_not_audio() const;
    /// 最近一轮扫描中"暂时读不到"的条目数(已入库并标记)
    [[nodiscard]] int last_scan_unreadable() const;

signals:
    void sgn_scan_progress(int processed, int total);
    void sgn_scan_finished();
    void sgn_library_changed();
    // 失效条目与存活条目同源(历史重复/移动)时的身份合并: 播放列表引用应从 from 改指 to
    void sgn_track_merged(const TrackId& from, const TrackId& to);

private:
    void apply_batch(const QVector<TrackUpdate>& batch);
    void on_scan_finished();
    void on_root_status(const QString& root, bool missing);
    // 扫描请求合并:同一时刻只跑一轮,期间到达的请求在结束后用最新快照再跑
    void request_scan(const QStringList& roots, bool all_roots, ScanMode mode);
    void dispatch_scan();
    [[nodiscard]] LibrarySnapshot make_snapshot() const;

    /// 本次扫描中"真实变化"的条目数(新增/元数据变/缺失状态变/路径迁移/清理)
    int scan_change_count_           = 0;
    int last_scan_removed_           = 0;
    int last_scan_merged_            = 0;
    int last_scan_skipped_not_audio_ = 0;
    int last_scan_unreadable_        = 0;
    bool last_scan_reconciled_       = false;

    bool scan_running_               = false;
    bool pending_scan_all_roots_     = false;
    ScanMode pending_scan_mode_      = ScanMode::Incremental;
    ScanMode running_scan_mode_      = ScanMode::Incremental;
    QStringList pending_scan_roots_;
    QSet<QString> missing_roots_; // 根目录缺失标注(独立于曲目 missing)

    std::unique_ptr<Library> library_;
    std::unique_ptr<LibraryRepo> repo_;
    LibraryScanner* scanner_ = nullptr; // 移入 worker 线程;线程结束时 deleteLater
    std::unique_ptr<LibraryFileWatcher> watcher_;
    QThread* worker_ = nullptr;
};
