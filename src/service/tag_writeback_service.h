#pragma once

#include "core/types.h"
#include "service/pending_tag_store.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QSet>
#include <QStringList>

struct AppContext;
class PlaylistController;
class PlaybackController;
class PlaylistManager;
class TagEditWidget;
class MainWindow;
class LibraryManager;

/**
 * @brief 标签写回: 全应用**唯一**的音频文件写入入口。
 *
 * 设计见 docs/design/tag_writeback.md:
 * - pending 只存语义化 delta(journal), 不持有整文件副本
 * - 提交时在同目录创建 staging(毫秒级存在): copy → 应用 delta → fsync → 校验 → rename
 * - POSIX 下 rename 对已打开的 fd 透明, 因此播放中保存标签零中断
 * - rename 不可用(Windows/特殊挂载)时才退化为"释放解码器 → 写入 → 重载"
 * - 写成功后统一收敛: 播放列表内存/缓存、库数据库、视图分档刷新、侧栏
 */
class TagWritebackService : public QObject
{
    Q_OBJECT

public:
    enum class WriteOrigin
    {
        PropertyPanel,
        LyricsPanel,
        Batch,
    };

    explicit TagWritebackService(AppContext& ctx, QObject* parent = nullptr);

    /// 属性面板入口(打开标签编辑窗口)
    void request_track_property(EntryId tid, const QString& filepath, const TrackMetaData& meta);

    /**
     * @brief 提交一次标签修改(异步)。
     *
     * @param delta 语义化修改: key → values(空 list = 删除该键); key 为
     *              TagLib 归一化形式(大写、无分隔符)
     */
    void submit(const QString& filepath, const QMap<QString, QStringList>& delta,
                WriteOrigin origin = WriteOrigin::PropertyPanel);

    [[nodiscard]] bool has_pending() const;
    [[nodiscard]] QStringList pending_paths() const;

    /// 切歌/停止/退出时的兜底检查点: 尽力提交全部 pending
    void flush_all(int timeout_ms = 3000);

    /// 启动恢复: 丢弃上次会话的未提交修改、清扫 staging 残留、按文件重同步状态
    void recover_after_crash();

signals:
    /// 元数据已收敛(refreshed 为权威值; changed 为 DSL 属性名集合, 供分档刷新)
    void sgn_meta_updated(const QString& normalized_path, const TrackMetaData& refreshed,
                          const QSet<QString>& changed_properties);
    /// 写入成功
    void sgn_write_finished(const QString& normalized_path);
    /// 写入失败(需用户知晓: 只读/空间不足等)
    void sgn_write_failed(const QString& normalized_path, const QString& error);
    /// 写入推迟(等安全点重试; 例如文件正被解码器占用)
    void sgn_write_deferred(const QString& normalized_path, const QString& error);

private:
    void enqueue_commit(const QString& normalized_path);
    void dispatch_next();
    void handle_commit_finished(const QString& normalized_path,
                                const QMap<QString, QStringList>& committed_delta, bool ok,
                                const QString& error);
    void converge(const QString& normalized_path, const TrackMetaData& refreshed,
                  const QSet<QString>& changed_properties);
    [[nodiscard]] static TrackMetaData projected_meta(const QString& normalized_path,
                                                      const QMap<QString, QStringList>& delta);

    AppContext& ctx_;
    PlaylistController* playlist_ctl_;
    PlaybackController* playback_ctl_;
    PlaylistManager* playlist_manager_;
    MainWindow* main_window_;
    LibraryManager* library_manager_;
    QPointer<TagEditWidget> tag_edit_widget_;

    PendingTagStore store_;

    QQueue<QString> commit_queue_;
    bool commit_busy_ = false;

    // 退化路径: 释放解码器后重跑提交, 完成后按此恢复播放
    struct ReloadState
    {
        qint64 position_ms = 0;
        bool resume        = false;
        bool pending       = false;
    };
    QHash<QString, ReloadState> reload_states_;
};
