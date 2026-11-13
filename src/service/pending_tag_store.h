#pragma once

#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

/**
 * @brief 一次待提交的标签修改(只存语义化 delta, **不持有任何文件**)。
 *
 * staging 文件只在 commit 的毫秒级窗口存在, 由 utils::media_file 管理。
 */
struct PendingEdit
{
    QString path;                     // 规范化后的原文件路径(唯一键)
    QMap<QString, QStringList> delta; // 累积修改: key → values (空 list = 删除该键)
    qint64 base_size  = 0;            // 首次保存时原文件的 size
    qint64 base_mtime = 0;            // 首次保存时原文件的 mtime(秒)
    QString origin;                   // "property" / "lyrics" / "batch"

    [[nodiscard]] bool is_null() const
    {
        return path.isEmpty();
    }
};

/**
 * @brief 未提交修改的持久化(journal)。
 *
 * 与设备无关(纯文本, 几 KB), 异常退出后按文件重同步即可, 原文件从未被触碰。
 */
class PendingTagStore
{
public:
    explicit PendingTagStore(QString file_path = {});

    [[nodiscard]] QString file_path() const
    {
        return file_path_;
    }
    void set_file_path(const QString& path);

    /// 默认位置: <AppDataLocation>/pending_writes.json
    [[nodiscard]] static QString default_file_path();

    bool load();
    bool save() const;

    void upsert(const PendingEdit& edit);
    bool remove(const QString& normalized_path);
    [[nodiscard]] bool contains(const QString& normalized_path) const;
    [[nodiscard]] PendingEdit find(const QString& normalized_path) const;
    [[nodiscard]] QVector<PendingEdit> entries() const;
    [[nodiscard]] int size() const
    {
        return static_cast<int>(items_.size());
    }
    void clear();

    /**
     * @brief 合并 delta: 逐键 last-write-wins(空 value list 保留为"删除该键")。
     */
    static void merge_delta(QMap<QString, QStringList>& target,
                            const QMap<QString, QStringList>& incoming);

private:
    QString file_path_;
    QHash<QString, PendingEdit> items_;
};
