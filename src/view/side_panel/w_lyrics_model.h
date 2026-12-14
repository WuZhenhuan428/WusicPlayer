#pragma once

#include "core/lyrics/lrc_parser.h"
#include "core/types.h"

#include <QAbstractListModel>
#include <QPainter>
#include <QString>
#include <QVariant>
#include <QVector>

class WLyricsModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum UserDefineRole // NOLINT(cppcoreguidelines-use-enum-class)
    {
        CurrentLine = Qt::UserRole + 1,
        CurrentTime,
    };

    explicit WLyricsModel(QObject* parent = nullptr);

    void set_default_info(const TrackMetaData& meta);
    /// 加载同目录同名 .lrc(成功时来源记为 Sidecar)
    bool set_local_lrc(const QString& filepath);
    /// 加载指定歌词文件(来源记为 External)
    bool set_lrc_file_path(const QString& lrc_path);
    /// 直接设置文本(来源由调用方声明, 例如标签内置 = Tag)
    bool set_raw_lyrics(const QString& raw_data, LyricsSource source = LyricsSource::Tag);

    /// 当前歌词来源(决定"编辑后保存"的目标)
    [[nodiscard]] LyricsSource lyrics_source() const
    {
        return source_;
    }
    /// Sidecar/External 时为歌词文件路径; Tag 时为音频路径
    [[nodiscard]] const QString& lyrics_source_path() const
    {
        return source_path_;
    }
    int get_row_by_position(qint64 pos_ms);
    QString raw_lyrics_text() const;
    void set_current_position(qint64 pos_ms);
    int current_row() const;
    QString prev_line_text() const;
    QString current_line_text() const;
    QString next_line_text() const;

    // QAbstractListModel interface
    QModelIndex index(int row, int column,
                      const QModelIndex& parent = QModelIndex()) const override;
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

signals:
    void current_line_changed(const QString& curr_text, const QString& next_text);
    void sgn_use_timeline_follow(bool enable);

private:
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    LrcParser parser_;
    LrcParser::LrcFile lrc_file_;
    QString raw_lyrics_text_;
    int current_row_     = -1;
    LyricsSource source_ = LyricsSource::None;
    QString source_path_;
};
