#pragma once

#include "model/library/library_track.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

// 文件时间戳快照:用于增量检测(size + mtime),并携带既有库身份与缺失状态
struct FileStamp
{
    qint64 size  = 0;
    qint64 mtime = 0;
    TrackId track_id;     // 已知路径对应的库身份(modified 时保留,避免身份漂移)
    bool missing = false; // 库内已标记缺失(文件恢复后即使大小/mtime 未变也要清除标记)
};
using LibrarySnapshot = QHash<QString, FileStamp>;

// 扫描结果:单个文件的变化分类
enum class TrackChange
{
    Added,    // 新增(快照无此路径)
    Modified, // 已修改(大小或 mtime 变化,保留原 track_id)
    Moved,    // 路径变化(重命名/移动),沿用 old_path 条目的 track_id
    Missing,  // 快照有但磁盘消失(增量扫描: 仅标记 missing,不删除)
    Removed,  // 快照有但磁盘消失(全量对账: 条目失效,应从库中删除)
};

// 扫描模式
enum class ScanMode
{
    Incremental, // 增量(文件监视器/单目录):缺失只标记,不删除
    Reconcile,   // 全量对账(刷新媒体库/启动/定时):清理失效条目,合并历史重复条目
};

struct TrackUpdate
{
    TrackChange change;
    QString path;           // 规范化路径(missing/removed 时为消失的路径,其余为当前路径)
    QString old_path;       // moved 时的原路径
    TrackId replacement_id; // removed 时: 建议把该条目的引用合并到的存活条目(可为空)
    LibraryTrack track;     // added/modified/moved 时有效
};

Q_DECLARE_METATYPE(TrackUpdate)
Q_DECLARE_METATYPE(QVector<TrackUpdate>)

/**
 * @brief 扫描引擎:在 worker 线程执行,只读文件系统,不碰数据库。
 *
 * 阶段 1 递归收集全部音频文件计算总数;阶段 2 与快照比对、分类、解析标签,
 * 分批通过信号回报结果;阶段 3 处理缺失文件(增量标记 / 对账清理)。
 */
class LibraryScanner : public QObject
{
    Q_OBJECT
public:
    explicit LibraryScanner(QObject* parent = nullptr);

    void start_scan(const QStringList& roots, const LibrarySnapshot& snapshot,
                    ScanMode mode = ScanMode::Incremental);

signals:
    void sgn_progress(int processed, int total);
    // 根目录可用性(独立于曲目缺失): missing=true 表示目录不存在/疑似未挂载,其曲目不做缺失或删除处理
    void sgn_root_status(const QString& root, bool missing);
    void sgn_batch_ready(QVector<TrackUpdate> batch);
    // 本轮统计: 明确非音频被跳过 / 无法定论但保留条目(unreadable)
    void sgn_finished(int skipped_not_audio, int unreadable);
};
