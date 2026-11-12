#pragma once

#include "core/config_manager/i_configurable.h"
#include "core/types.h"
#include "model/library/library_browse_model.h"

#include <QTimer>
#include <QWidget>

#include <functional>

class LibraryManager;
class PlaybackQueueService;
class QComboBox;
class QLineEdit;
class QMenu;
class QModelIndex;
class QPushButton;
class QTreeView;

/**
 * @brief 媒体库浏览控件:分类浏览 + 实时 FTS5 搜索 + 入队即播。
 *
 * 布局(自上而下):
 *   [分类 ComboBox("Custom (DSL)..." 项弹编辑框)] [配置→设置面板-媒体库]
 *   [搜索 QLineEdit(防抖)]
 *   [QTreeView 分组树(分组节点默认折叠, 组标题跨列显示)]
 *
 * 双击曲目 → 经 PlaybackQueueService 入队即播(未注入时发 sgn_play_requested 兜底);
 * 双击分组节点 → 展开/折叠。
 *
 * 右键 Item:复制 / 播放 / 添加到播放列表 / 刷新(分组节点与曲目节点统一;不提供背景右键)。
 * 表头右键:插入 / 重命名 / 删除列(与播放列表共用同一套编辑菜单)。
 * 拖拽源:曲目行携带库曲目 TrackId;分组行展开为该组全部曲目;多选混合节点为无效拖拽。
 *
 * 依赖注入均非拥有、可空:set_library_manager / set_playback_queue_service。
 *
 * 持久化(config_sub_key = "library_browser"):分类、关键字、列定义、树表头状态、
 * DSL 草稿(未应用的自定义规则文本也会保留)。
 */
class LibraryBrowserWidget : public QWidget, public IConfigurable
{
    Q_OBJECT
public:
    explicit LibraryBrowserWidget(QWidget* parent = nullptr);

    void set_library_manager(LibraryManager* lib);
    void set_playback_queue_service(PlaybackQueueService* svc);

    [[nodiscard]] LibraryBrowseModel* model() const
    {
        return model_;
    }

    // 需要目标播放列表(右键子菜单用):返回 (id, name) 列表(含当前列表)
    using PlaylistListProvider = std::function<QVector<QPair<PlaylistId, QString>>()>;
    void set_playlist_list_provider(PlaylistListProvider provider);

    // config S/L interface
    void load_from_json(const QJsonObject& json) override;
    QJsonObject save_to_json() override;
    [[nodiscard]] QString config_sub_key() const override;

signals:
    // 双击库曲目请求播放(PlaybackQueueService 未注入时的兜底路径)
    void sgn_play_requested(const TrackId& track_id);
    // 播放一组库曲目(右键"播放"批量)
    void sgn_play_tracks_requested(QVector<TrackId> track_ids);
    // 把库曲目复制到目标播放列表(右键"Add to Playlist")
    void sgn_add_tracks_to_playlist(PlaylistId dst_pid, QVector<TrackId> track_ids);
    // 右键菜单: 刷新媒体库
    void sdn_refresh_library_requested();
    // 配置按钮:跳转设置面板 "Media Library" 页
    void sgn_open_library_settings_requested();

private:
    void init_ui();
    void init_connections();
    void on_grouping_changed(int index);
    void on_keyword_changed(const QString& keyword);
    void on_double_clicked(const QModelIndex& index);
    void call_tree_context_menu(const QPoint& pos);
    void show_header_context_menu(const QPoint& pos);
    // 组标题跨列显示: 不受第 0 列宽度限制, 完整展示(与播放列表一致)
    void apply_group_span();

    // DSL 自定义分类: 弹编辑对话框(复用播放列表的 WSortTypeSetDialog)
    void open_dsl_dialog();
    // 把模型当前状态(预设 or DSL)同步到分类下拉框
    void sync_grouping_combo();

    QComboBox* cb_grouping_    = nullptr;
    QPushButton* btn_config_   = nullptr;
    QLineEdit* le_keyword_     = nullptr;
    QTreeView* tree_           = nullptr;
    LibraryBrowseModel* model_ = nullptr;
    QTimer* tim_input_         = nullptr;
    PlaylistListProvider playlist_provider_;
    // DSL 草稿: 每次打开编辑框都以上次内容预填(即使当时未应用/未通过校验)
    QString dsl_draft_;

    LibraryManager* lib_             = nullptr; // 非拥有
    PlaybackQueueService* queue_svc_ = nullptr; // 非拥有
};
