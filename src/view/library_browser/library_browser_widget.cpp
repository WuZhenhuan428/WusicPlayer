#include "view/library_browser/library_browser_widget.h"

#include "model/library/library_manager.h"
#include "model/playback_queue/playback_queue_service.h"
#include "view/common/view_menus.h"
#include "view/playlist/playlist_widgets.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QModelIndexList>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeView>
#include <QVBoxLayout>

#include <functional>
#include <utility>

namespace
{
// 分类下拉框 "Custom (DSL)" 项的 data 标记(与 LibraryGrouping 枚举不冲突)
constexpr int kCustomGroupingData = 10000;
} // namespace

LibraryBrowserWidget::LibraryBrowserWidget(QWidget* parent) : QWidget(parent)
{
    init_ui();
    init_connections();
}

void LibraryBrowserWidget::init_ui()
{
    cb_grouping_ = new QComboBox;
    cb_grouping_->addItem(tr("Artist"), std::to_underlying(LibraryGrouping::Artist));
    cb_grouping_->addItem(tr("Album"), std::to_underlying(LibraryGrouping::Album));
    cb_grouping_->addItem(tr("Genre"), std::to_underlying(LibraryGrouping::Genre));
    cb_grouping_->addItem(tr("Folder"), std::to_underlying(LibraryGrouping::Folder));
    cb_grouping_->addItem(tr("Year"), std::to_underlying(LibraryGrouping::Year));
    cb_grouping_->addItem(tr("None"), std::to_underlying(LibraryGrouping::None));
    cb_grouping_->addItem(tr("Custom (DSL)..."), kCustomGroupingData);

    btn_config_ = new QPushButton(tr("Configure"));
    btn_config_->setToolTip(
        tr("Goto Settings->Library (the only entrance of setting library paths)"));

    auto* top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(2);
    top->addWidget(cb_grouping_, 1);
    top->addWidget(btn_config_);

    le_keyword_ = new QLineEdit;
    le_keyword_->setPlaceholderText(tr("Search in library (FTS5)..."));

    tree_ = new QTreeView;
    tree_->setAlternatingRowColors(true);
    tree_->setUniformRowHeights(true);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // 拖拽源(拖到播放列表树 / 歌曲表)
    tree_->setDragEnabled(true);
    tree_->setDragDropMode(QAbstractItemView::DragOnly);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->header()->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->header()->setSectionsMovable(true);
    tree_->header()->setStretchLastSection(true);

    auto* vbl = new QVBoxLayout(this);
    vbl->setContentsMargins(2, 2, 2, 2);
    vbl->setSpacing(2);
    vbl->addLayout(top);
    vbl->addWidget(le_keyword_);
    vbl->addWidget(tree_, 1);

    model_ = new LibraryBrowseModel(nullptr, this);
    tree_->setModel(model_);
    // 表头必须先挂上模型才有 section, 否则带列索引的 setSectionResizeMode 会断言/越界
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree_->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    apply_group_span();

    tim_input_ = new QTimer(this);
    tim_input_->setSingleShot(true);
    tim_input_->setInterval(200);
}

void LibraryBrowserWidget::init_connections()
{
    connect(cb_grouping_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &LibraryBrowserWidget::on_grouping_changed);
    connect(le_keyword_, &QLineEdit::textChanged, this, &LibraryBrowserWidget::on_keyword_changed);
    connect(tim_input_, &QTimer::timeout, this, [this]() {
        if (model_ != nullptr) {
            model_->set_keyword(le_keyword_->text());
        }
    });
    connect(btn_config_, &QPushButton::clicked, this,
            &LibraryBrowserWidget::sgn_open_library_settings_requested);
    connect(tree_, &QTreeView::doubleClicked, this, &LibraryBrowserWidget::on_double_clicked);
    connect(tree_, &QTreeView::customContextMenuRequested, this,
            &LibraryBrowserWidget::call_tree_context_menu);
    connect(tree_->header(), &QHeaderView::customContextMenuRequested, this,
            &LibraryBrowserWidget::show_header_context_menu);
    // 重建 / 列变更后重新标记组标题跨列(跨列信息由视图保存, 不随模型保留)
    connect(model_, &QAbstractItemModel::modelReset, this, &LibraryBrowserWidget::apply_group_span);
    connect(model_, &QAbstractItemModel::columnsInserted, this,
            &LibraryBrowserWidget::apply_group_span);
    connect(model_, &QAbstractItemModel::columnsRemoved, this,
            &LibraryBrowserWidget::apply_group_span);
}

void LibraryBrowserWidget::set_playlist_list_provider(PlaylistListProvider provider)
{
    playlist_provider_ = std::move(provider);
}

void LibraryBrowserWidget::set_library_manager(LibraryManager* lib)
{
    lib_ = lib;
    if (model_ != nullptr) {
        model_->set_library(lib);
    }
}

void LibraryBrowserWidget::set_playback_queue_service(PlaybackQueueService* svc)
{
    queue_svc_ = svc;
}

void LibraryBrowserWidget::on_grouping_changed(int index)
{
    if (model_ == nullptr) {
        return;
    }
    const int g = cb_grouping_->itemData(index).toInt();
    if (g == kCustomGroupingData) {
        open_dsl_dialog(); // 选中 "Custom (DSL)" → 弹出编辑对话框
        return;
    }
    // 预设: set_grouping 内部会清除 DSL
    model_->set_grouping(static_cast<LibraryGrouping>(g));
}

void LibraryBrowserWidget::open_dsl_dialog()
{
    if (model_ == nullptr) {
        return;
    }
    WSortTypeSetDialog dlg(this);
    // 预填 DSL 草稿(未应用/未通过校验的内容也保留), 首次打开则用当前生效规则
    dlg.set_text(dsl_draft_.isEmpty() ? model_->dsl_source() : dsl_draft_);
    const int result = dlg.exec();
    // 无论确定与否都记住文本: 下次打开继续编辑, 而不是从空开始
    dsl_draft_       = dlg.get_text();
    if (result == QDialog::Accepted) {
        model_->set_dsl_grouping(dsl_draft_); // 空文本 → 清除 DSL
        if (!model_->dsl_error().isEmpty()) {
            QMessageBox::warning(this, tr("DSL Error"), model_->dsl_error());
        }
    }
    sync_grouping_combo();
}

void LibraryBrowserWidget::sync_grouping_combo()
{
    if (model_ == nullptr || cb_grouping_ == nullptr) {
        return;
    }
    QSignalBlocker block(cb_grouping_);
    if (model_->has_dsl()) {
        const int idx = cb_grouping_->findData(kCustomGroupingData);
        if (idx >= 0) {
            cb_grouping_->setCurrentIndex(idx);
        }
    } else {
        const int idx = cb_grouping_->findData(static_cast<int>(model_->grouping()));
        if (idx >= 0) {
            cb_grouping_->setCurrentIndex(idx);
        }
    }
}

void LibraryBrowserWidget::load_from_json(const QJsonObject& json)
{
    const QJsonObject obj = json.value(this->config_sub_key()).toObject();

    // 分类(先恢复模型分组,再同步下拉框,避免触发多余重建)
    if (model_ != nullptr) {
        const int g = obj.value("grouping").toInt(std::to_underlying(LibraryGrouping::Artist));
        model_->set_grouping(static_cast<LibraryGrouping>(g));
    }

    // DSL 自定义分类(存在则优先于预设)
    if (model_ != nullptr) {
        const QString dsl = obj.value("dsl_grouping").toString();
        if (!dsl.trimmed().isEmpty()) {
            model_->set_dsl_grouping(dsl);
            if (!model_->dsl_error().isEmpty()) {
                model_->clear_dsl_grouping(); // 历史规则失效则回退预设
            }
        }
    }
    sync_grouping_combo();

    // 关键字(直接设置模型;QLineEdit 仅展示)
    const QString keyword = obj.value("keyword").toString();
    le_keyword_->setText(keyword);
    if (model_ != nullptr) {
        model_->set_keyword(keyword);
    }

    // 列定义(名称/字段;先于表头状态恢复, 因为表头状态依赖列数)
    if (model_ != nullptr) {
        const QJsonArray cols = obj.value("columns").toArray();
        if (!cols.isEmpty()) {
            QVector<TableColumn> columns;
            columns.reserve(cols.size());
            for (const auto& v : cols) {
                const QJsonObject c = v.toObject();
                const QString type  = c.value("type").toString();
                TableColumn column;
                column.header_name = c.value("name").toString();
                column.sort_type   = type.isEmpty()
                                         ? SortType::NotSorted
                                         : gMapStrToSorttype.value(type, SortType::NotSorted);
                columns.push_back(column);
            }
            model_->set_columns(columns);
        }
    }

    // DSL 草稿(未应用的自定义规则文本)
    dsl_draft_ = obj.value("dsl_draft").toString();

    // 树表头状态(列宽/顺序/可见性)
    const QByteArray state =
        QByteArray::fromBase64(obj.value("tree_header_state").toString().toUtf8());
    if (!state.isEmpty()) {
        tree_->header()->restoreState(state);
    }
    apply_group_span();
}

QJsonObject LibraryBrowserWidget::save_to_json()
{
    QJsonObject obj;
    obj["grouping"] =
        static_cast<int>(model_ != nullptr ? model_->grouping() : LibraryGrouping::Artist);
    obj["keyword"]      = le_keyword_->text();
    obj["dsl_grouping"] = (model_ != nullptr) ? model_->dsl_source() : QString();
    // 草稿为空时回落到已生效规则, 保证下次打开仍有内容
    obj["dsl_draft"]    = dsl_draft_.isEmpty() ? obj["dsl_grouping"].toString() : dsl_draft_;

    QJsonArray cols;
    if (model_ != nullptr) {
        for (const TableColumn& column : model_->get_columns()) {
            QJsonObject c;
            c["name"] = column.header_name;
            // 反查字段名(SortType → DSL 属性名), 供下次启动还原; 空串 = NotSorted
            QString type;
            for (auto it = gMapStrToSorttype.constBegin(); it != gMapStrToSorttype.constEnd();
                 ++it) {
                if (it.value() == column.sort_type) {
                    type = it.key();
                    break;
                }
            }
            c["type"] = type;
            cols.append(c);
        }
    }
    obj["columns"]           = cols;
    obj["tree_header_state"] = QString::fromUtf8(tree_->header()->saveState().toBase64());
    return obj;
}

QString LibraryBrowserWidget::config_sub_key() const
{
    return "library_browser";
}

void LibraryBrowserWidget::on_keyword_changed([[maybe_unused]] const QString& keyword)
{
    tim_input_->start(); // 防抖
}

void LibraryBrowserWidget::on_double_clicked(const QModelIndex& index)
{
    if (model_ == nullptr || !index.isValid()) {
        return;
    }
    if (index.parent().isValid()) {
        // 曲目行 → 入队即播
        const std::optional<TrackId> tid = model_->track_id_at(index);
        if (!tid.has_value()) {
            return;
        }
        if (queue_svc_ != nullptr) {
            queue_svc_->play_library_track(*tid);
        } else {
            emit sgn_play_requested(*tid);
        }
        return;
    }
    // 分组节点 → 展开/折叠
    const bool expanded = tree_->isExpanded(index);
    tree_->setExpanded(index, !expanded);
}

void LibraryBrowserWidget::call_tree_context_menu(const QPoint& pos)
{
    if (model_ == nullptr) {
        return;
    }
    const QModelIndex clicked = tree_->indexAt(pos);
    if (!clicked.isValid()) {
        return; // 不提供背景右键
    }
    // 右键可能落在任意列; 选中行以第 0 列索引返回, 比较前先统一到第 0 列
    const QModelIndex clicked_row = clicked.sibling(clicked.row(), 0);
    if (!clicked_row.isValid()) {
        return;
    }
    // 收集右键行(或多选集合)对应的库曲目;组节点展开为该组全部
    QModelIndexList rows;
    if (tree_->selectionModel()) {
        rows = tree_->selectionModel()->selectedRows(0);
    }
    if (!rows.contains(clicked_row)) {
        rows = {clicked_row}; // 右键未选中的行: 只作用于该行
    }
    const QVector<TrackId> tids = model_->collect_track_ids(rows);

    QMenu menu(this);
    // 复制: 父级(分组)与子级(曲目)均可用, 取当前位置单元格文本
    view_menus::add_copy_action(&menu, clicked, this);

    if (!tids.isEmpty()) {
        menu.addSeparator();
        QAction* act_play    = menu.addAction(tr("&Play"));
        QAction* act_add_sub = menu.addAction(tr("Add to Playlist...")); // 占位,下转为子菜单
        menu.addSeparator();
        QAction* act_refresh = menu.addAction(tr("&Refresh Library"));

        connect(act_play, &QAction::triggered, this, [this, tids]() {
            if (queue_svc_ != nullptr) {
                for (const TrackId& tid : tids) {
                    queue_svc_->play_library_track(tid);
                }
            } else if (tids.size() == 1) {
                emit sgn_play_requested(tids.first());
            }
        });
        connect(act_refresh, &QAction::triggered, this,
                &LibraryBrowserWidget::sgn_refresh_library_requested);

        // Add to Playlist 子菜单(替换占位项)
        if (playlist_provider_) {
            const auto lists = playlist_provider_();
            if (!lists.isEmpty()) {
                menu.removeAction(act_add_sub);
                auto* sub = menu.addMenu(tr("Add to Playlist..."));
                for (const auto& [pid, name] : lists) {
                    QAction* act = sub->addAction(name);
                    connect(act, &QAction::triggered, this,
                            [this, pid, tids]() { emit sgn_add_tracks_to_playlist(pid, tids); });
                }
            } else {
                act_add_sub->setEnabled(false);
            }
        } else {
            act_add_sub->setEnabled(false);
        }
    }

    menu.exec(tree_->viewport()->mapToGlobal(pos));
}

void LibraryBrowserWidget::show_header_context_menu(const QPoint& pos)
{
    if (model_ == nullptr) {
        return;
    }
    view_menus::exec_column_edit_menu(this, tree_->header(), model_, pos);
}

void LibraryBrowserWidget::apply_group_span()
{
    if (model_ == nullptr || tree_ == nullptr) {
        return;
    }
    // 组行跨列显示组名 + 计数, 不受第 0 列宽度限制(与播放列表的分组行一致)
    std::function<void(const QModelIndex&)> walk = [&](const QModelIndex& parent) {
        const int rows = model_->rowCount(parent);
        for (int row = 0; row < rows; ++row) {
            const QModelIndex idx = model_->index(row, 0, parent);
            if (!idx.isValid() || !model_->hasChildren(idx)) {
                continue;
            }
            tree_->setFirstColumnSpanned(row, parent, true);
            walk(idx);
        }
    };
    walk(QModelIndex());
}
