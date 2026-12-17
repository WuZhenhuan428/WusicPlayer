#include "view/song_table/song_table_view.h"

#include "view/common/view_menus.h"

#include <QAbstractItemModel>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMimeData>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("song_table_view", {"console", "gui"});
} // namespace

namespace
{
QVector<TrackId> decode_library_tracks(const QMimeData* mime)
{
    if (!mime) {
        return {};
    }
    const QByteArray raw = mime->data(QString::fromLatin1(wusic::kLibraryTracksMime));
    if (raw.isEmpty()) {
        return {};
    }
    QVector<TrackId> tids;
    const QJsonArray arr = QJsonDocument::fromJson(raw).array();
    for (const auto& v : arr) {
        const TrackId tid = TrackId::from_string(v.toString());
        if (!tid.is_null()) {
            tids.push_back(tid);
        }
    }
    return tids;
}
} // namespace

SongTableDropView::SongTableDropView(QWidget* parent) : QTreeView(parent)
{
    setAcceptDrops(true);
    // 作为拖拽源:多选曲目 → 拖到播放列表树(列表→列表);不接收自身拖入
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
}

void SongTableDropView::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasFormat(QString::fromLatin1(wusic::kLibraryTracksMime))) {
        event->acceptProposedAction();
        return;
    }
    QTreeView::dragEnterEvent(event);
}

void SongTableDropView::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasFormat(QString::fromLatin1(wusic::kLibraryTracksMime))) {
        event->acceptProposedAction();
        return;
    }
    QTreeView::dragMoveEvent(event);
}

void SongTableDropView::dropEvent(QDropEvent* event)
{
    const QVector<TrackId> tids = decode_library_tracks(event->mimeData());
    if (tids.isEmpty()) {
        QTreeView::dropEvent(event);
        return;
    }
    emit sgn_library_tracks_dropped(tids);
    event->acceptProposedAction();
}

SongTableView::SongTableView(QWidget* parent) : QWidget(parent)
{
    init_ui();
    init_connections();
}

void SongTableView::init_ui()
{
    tree_view_ = new SongTableDropView;
    tree_view_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_view_->setSortingEnabled(true);
    tree_view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree_view_->setAlternatingRowColors(true);
    tree_header_ = tree_view_->header();
    tree_header_->setSectionsMovable(true);
    tree_header_->setFirstSectionMovable(true);
    tree_header_->setMinimumSectionSize(30);
    tree_header_->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    tree_header_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_view_->setHeaderHidden(false);
    tree_header_->setVisible(true);
    // 组节点(有子节点)显示展开/收起箭头,类似 LibraryBrowser
    tree_view_->setRootIsDecorated(true);
    tree_view_->setIndentation(12);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(tree_view_);
}

void SongTableView::init_connections()
{
    connect(tree_view_, &QTreeView::customContextMenuRequested, this,
            &SongTableView::call_song_context_menu);
    connect(tree_view_, &QTreeView::doubleClicked, this, [this](const QModelIndex& index) {
        if (!index.isValid()) {
            return;
        }
        auto* model = tree_view_->model();
        // 组节点(有子节点)双击 → 展开/折叠, 与 LibraryBrowser 行为一致
        if (model && model->hasChildren(index)) {
            tree_view_->setExpanded(index, !tree_view_->isExpanded(index));
            return;
        }
        emit sgn_play_track_by_model_index(index);
    });
    connect(tree_view_, &SongTableDropView::sgn_library_tracks_dropped, this,
            &SongTableView::sgn_library_tracks_dropped);
    connect(tree_header_, &QHeaderView::customContextMenuRequested, this,
            &SongTableView::show_header_context_menu);
}

void SongTableView::set_model(QAbstractItemModel* model)
{
    tree_view_->setModel(model);
    if (!model) {
        return;
    }
    // 必须在模型挂到视图之后再设置列宽模式, 否则表头尚无 section 会触发 QHeaderView 断言
    if (model->columnCount() > 0) {
        tree_header_->setSectionResizeMode(0, QHeaderView::Interactive);
    }
    connect(model, &QAbstractItemModel::modelReset, this, &SongTableView::update_song_view,
            Qt::UniqueConnection);
}

void SongTableView::update_song_view()
{
    QAbstractItemModel* model = tree_view_->model();
    if (!model) {
        return;
    }

    // 批量设置: 分组多时逐次 setExpanded 会触发大量布局/重绘(卡顿来源)
    const bool updates_enabled = tree_view_->updatesEnabled();
    tree_view_->setUpdatesEnabled(false);

    // 递归展开所有分组层级(含多级分组), 组行跨列合并
    std::function<void(const QModelIndex&)> expand_all = [&](const QModelIndex& parent) {
        const int rows = model->rowCount(parent);
        for (int row = 0; row < rows; ++row) {
            const QModelIndex idx = model->index(row, 0, parent);
            if (!model->hasChildren(idx)) {
                continue;
            }
            tree_view_->setFirstColumnSpanned(row, parent, true);
            tree_view_->setExpanded(idx, true);
            expand_all(idx);
        }
    };
    expand_all(QModelIndex());

    tree_view_->setUpdatesEnabled(updates_enabled);
}

QTreeView* SongTableView::tree_view() const
{
    return tree_view_;
}

QHeaderView* SongTableView::tree_header() const
{
    return tree_header_;
}

void SongTableView::call_song_context_menu(const QPoint& pos)
{
    const QModelIndex clicked = tree_view_->indexAt(pos);
    if (!clicked.isValid()) {
        return;
    }
    const QModelIndex index   = clicked.sibling(clicked.row(), 0);

    QAbstractItemModel* model = tree_view_->model();
    if (!model) {
        return;
    }

    // 组节点(有子节点):仅提供"复制"(复制组标题),不提供曲目操作
    if (model->data(index, wusic::kPlaylistIsGroupRole).toBool()) {
        QMenu group_menu(this);
        view_menus::add_copy_action(&group_menu, clicked, this);
        group_menu.exec(tree_view_->viewport()->mapToGlobal(pos));
        return;
    }

    auto entry_id_at = [model](const QModelIndex& idx) -> EntryId {
        return EntryId::from_string(model->data(idx, wusic::kPlaylistEntryIdRole).toString());
    };

    // 收集选中曲目(组节点没有 EntryId, 会被过滤)
    QVector<EntryId> selected;
    const auto rows = tree_view_->selectionModel() ? tree_view_->selectionModel()->selectedRows(0)
                                                   : QModelIndexList{};
    if (rows.contains(index)) {
        for (const QModelIndex& idx : rows) {
            const EntryId eid = entry_id_at(idx);
            if (!eid.is_null()) {
                selected.push_back(eid);
            }
        }
    }
    // 右键不在当前多选集合内 → 按单选处理(只对右键所在行)
    if (selected.isEmpty()) {
        const EntryId eid = entry_id_at(index);
        if (eid.is_null()) {
            return; // 组节点上右键:不提供曲目操作
        }
        selected.push_back(eid);
    }

    QMenu menu(this);
    // 复制当前位置的文本(父级/子级均可用)
    view_menus::add_copy_action(&menu, clicked, this);
    menu.addSeparator();

    if (selected.size() == 1) {
        // ---- 单选菜单:保持现有功能 + Add to Playlist ----
        const TrackMetaData meta =
            model->data(index, wusic::kPlaylistMetaRole).value<TrackMetaData>();
        const QString path             = meta.filepath;
        const EntryId tid              = selected.first();

        QAction* act_play              = menu.addAction(tr("&Play"));
        QAction* act_remove            = menu.addAction(tr("&Remove"));
        QAction* act_remove_missing    = menu.addAction(tr("Remove &Missing Tracks"));
        QAction* act_remove_duplicates = menu.addAction(tr("Remove &Duplicate Tracks"));
        menu.addSeparator();
        build_add_to_playlist_menu(&menu, selected);
        menu.addSeparator();
        QAction* act_open = menu.addAction(tr("&Open in file explorer"));
        QAction* act_prop = menu.addAction(tr("Property"));

        connect(act_play, &QAction::triggered, this,
                [this, index]() { emit sgn_play_track_by_model_index(index); });
        connect(act_prop, &QAction::triggered, this,
                [this, tid, meta, path] { emit sgn_track_property_requested(tid, path, meta); });
        connect(act_open, &QAction::triggered, this, [path]() {
            QFileInfo file_info(path);
            const QUrl url = QUrl::fromLocalFile(file_info.absolutePath());
            if (!QDesktopServices::openUrl(url)) {
                logger->debug("Failed to open folder: {}", file_info.absolutePath());
            }
        });
        connect(act_remove, &QAction::triggered, this,
                [this, tid]() { emit sgn_remove_track_requested(tid); });
        connect(act_remove_missing, &QAction::triggered, this,
                &SongTableView::sgn_remove_missing_tracks_requested);
        connect(act_remove_duplicates, &QAction::triggered, this,
                &SongTableView::sgn_remove_duplicate_tracks_requested);
    } else {
        // ---- 多选菜单:批量 Remove + 清理重复 + Add to Playlist ----
        QAction* act_remove            = menu.addAction(tr("&Remove Selected"));
        QAction* act_remove_duplicates = menu.addAction(tr("Remove &Duplicate Tracks"));
        build_add_to_playlist_menu(&menu, selected);
        connect(act_remove, &QAction::triggered, this,
                [this, selected]() { emit sgn_remove_tracks_requested(selected); });
        connect(act_remove_duplicates, &QAction::triggered, this,
                &SongTableView::sgn_remove_duplicate_tracks_requested);
    }

    menu.exec(tree_view_->viewport()->mapToGlobal(pos));
}

void SongTableView::build_add_to_playlist_menu(QMenu* menu, const QVector<EntryId>& track_ids)
{
    if (track_ids.isEmpty() || !playlist_provider_) {
        return;
    }
    auto* sub        = menu->addMenu(tr("Add to Playlist..."));
    const auto lists = playlist_provider_();
    if (lists.isEmpty()) {
        QAction* empty = sub->addAction(tr("(No playlist)"));
        empty->setEnabled(false);
        return;
    }
    for (const auto& [pid, name] : lists) {
        QAction* act = sub->addAction(name);
        connect(act, &QAction::triggered, this,
                [this, pid, track_ids]() { emit sgn_copy_tracks_to_playlist(pid, track_ids); });
    }
}

void SongTableView::set_playlist_list_provider(PlaylistListProvider provider)
{
    playlist_provider_ = std::move(provider);
}

void SongTableView::show_header_context_menu(const QPoint& pos)
{
    auto* editable = dynamic_cast<IColumnEditable*>(tree_view_->model());
    if (editable == nullptr) {
        return;
    }
    view_menus::exec_column_edit_menu(this, tree_header_, editable, pos);
}

void SongTableView::select_current_track(const QModelIndex& index)
{
    auto* selection = this->tree_view_->selectionModel();
    if (!selection || !index.isValid()) {
        return;
    }
    selection->setCurrentIndex(index,
                               QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    this->tree_view_->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void SongTableView::load_from_json(const QJsonObject& json)
{
    const QJsonObject obj = json.value(this->config_sub_key()).toObject();
    tree_header_->blockSignals(true);
    tree_header_->restoreState(
        QByteArray::fromBase64(obj.value("tree_header_state").toString().toUtf8()));
    tree_header_->blockSignals(false);
}

QJsonObject SongTableView::save_to_json()
{
    QJsonObject obj;
    obj["tree_header_state"] = QString::fromUtf8(tree_header_->saveState().toBase64());
    return obj;
}

QString SongTableView::config_sub_key() const
{
    return "song_table_view";
}
