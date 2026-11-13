#pragma once
#include "w_lyrics_model.h"

#include "core/types.h"
#include <QListView>
#include <QObject>
#include <QWheelEvent>
#include <QWidget>

class WLyricsPanel : public QListView
{
    Q_OBJECT
public:
    explicit WLyricsPanel(QWidget* parent = nullptr);

    void scroll_by_position(qint64 position_ms);
    bool set_raw_lyrics(const QString& raw_data, LyricsSource source = LyricsSource::Tag);
    bool set_local_lrc(const QString& filepath);
    bool set_lrc_file_path(const QString& lrc_path);
    [[nodiscard]] QString raw_lyrics_text() const;
    void set_default_info(const TrackMetaData& meta);

    /// 当前歌词来源及其路径(由内部模型维护)
    [[nodiscard]] LyricsSource lyrics_source() const;
    [[nodiscard]] QString lyrics_source_path() const;

protected:
    void wheelEvent(QWheelEvent* event) override;

private:
    WLyricsModel* lrc_model_;
};
