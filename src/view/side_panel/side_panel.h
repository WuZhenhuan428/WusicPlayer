#pragma once

#include "core/types.h"
#include "view/side_panel/elided_label.h"
#include "view/side_panel/w_lyrics_panel.h"

#include <QLabel>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QResizeEvent>
#include <QSplitter>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>

class LyricsSearchWidget;

class SidePanel : public QWidget
{
    Q_OBJECT
public:
    explicit SidePanel(QWidget* parent = nullptr);

    void load_cover(const QString& filepath);
    void load_meta_data(const TrackMetaData& meta);
    [[nodiscard]] WLyricsPanel* get_lyrics_panel() const;
    bool load_lyrics(const TrackMetaData& meta);

    /// 标签写入器(由组合根注入): 统一走 TagWritebackService
    using TagWriter =
        std::function<void(const QString& filepath, const QMap<QString, QStringList>& tags)>;
    void set_tag_writer(TagWriter writer);

    [[nodiscard]] QSize minimumSizeHint() const override;

signals:
    void sgn_desktop_lyrics_config_requested();
    void sgn_toggle_desktop_lyrics();
    void sgn_toggle_desktop_lyrics_lock();

private slots:
    void show_lyrics_context_menu(const QPoint& pos);

private:
    /// 菜单顶部的来源标记文案("Embedded tag" / "xxx.lrc" / "No lyrics")
    [[nodiscard]] QString lyrics_source_label() const;
    /// 打开歌词编辑器, 并按当前来源执行对应的保存动作
    void open_lyrics_editor();
    /// 按来源保存歌词(标签 / 原歌词文件 / 新建 sidecar)
    void save_lyrics_by_source(const QString& text);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    QLabel* lb_cover_;
    WLyricsPanel* lyrics_panel_;
    QPixmap original_cover_;
    QSplitter* panel_splitter_;

    ElidedLabel* lb_title_;
    ElidedLabel* lb_album_;

    QVBoxLayout* vbl_main_;
    QTimer* resize_timer_;
    TrackMetaData last_lyrics_meta_;
    bool has_last_lyrics_meta_ = false;
    QPointer<LyricsSearchWidget> lyrics_search_widget_;
    TagWriter tag_writer_;
    void update_cover_scale();
};
