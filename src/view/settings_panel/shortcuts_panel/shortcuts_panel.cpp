#include "shortcuts_panel.h"

#include "core/config_manager/config_manager.h"
#include "view/dialogs/keyboard_input_read_dialog.h"
#include <model/shortcuts_view_model/shortcuts_view_model.hpp>

#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QSortFilterProxyModel>

namespace
{

/// 只在 动作名/键位/分组 三列里匹配; "状态"列(Conflict)是计算结果, 不该被搜索命中
class ShortcutsFilterProxy : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    void set_needle(const QString& needle)
    {
        if (needle_ == needle) {
            return;
        }
        beginFilterChange();
        needle_ = needle;
        endFilterChange();
    }

protected:
    [[nodiscard]] bool filterAcceptsRow(int row, const QModelIndex& parent) const override
    {
        if (needle_.isEmpty()) {
            return true;
        }
        const QAbstractItemModel* source = sourceModel();
        if (source == nullptr) {
            return true;
        }
        for (int column = 0; column < ShortcutsViewModel::ColConflict; ++column) {
            const QString text =
                source->index(row, column, parent).data(Qt::DisplayRole).toString();
            if (text.contains(needle_, Qt::CaseInsensitive)) {
                return true;
            }
        }
        return false;
    }

private:
    QString needle_;
};

} // namespace

ShortcutsPanel::ShortcutsPanel(ConfigManager* cfg_mgr, QWidget* parent) :
    QWidget(parent), cfg_mgr_(cfg_mgr)
{
    lb_search_       = new QLabel(tr("Search functions:"), this);
    le_search_       = new QLineEdit(this);
    hbl_search_line_ = new QHBoxLayout();

    hbl_search_line_->addWidget(lb_search_);
    hbl_search_line_->addWidget(le_search_);

    table_view_shortcuts_ = new QTableView(this);
    // 模型是只读快照: 改键只能走双击 -> 按键捕获对话框
    table_view_shortcuts_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_view_shortcuts_->verticalHeader()->setVisible(false);
    table_view_shortcuts_->horizontalHeader()->setStretchLastSection(true);

    btn_apply_   = new QPushButton(tr("Apply"), this);
    btn_restore_ = new QPushButton(tr("Restore"), this);
    btn_default_ = new QPushButton(tr("Default"), this);
    hbl_buttom_  = new QHBoxLayout();
    hbl_buttom_->addWidget(btn_apply_);
    hbl_buttom_->addWidget(btn_restore_);
    hbl_buttom_->addWidget(btn_default_);

    vbl_main_ = new QVBoxLayout();
    vbl_main_->addLayout(hbl_search_line_);
    vbl_main_->addWidget(table_view_shortcuts_);
    vbl_main_->addLayout(hbl_buttom_);

    this->setLayout(vbl_main_);

    QJsonObject config_obj = ConfigManager::read_sub_config(ShortcutsPanel::config_sub_key());
    this->load_from_json(config_obj);

    connect(btn_apply_, &QPushButton::clicked, this, [this]() { emit sgn_apply_config(); });
    connect(btn_default_, &QPushButton::clicked, this, [this]() { emit sgn_default_config(); });
    connect(btn_restore_, &QPushButton::clicked, this, [this]() { emit sgn_restore_config(); });

    auto* proxy  = new ShortcutsFilterProxy(this);
    proxy_model_ = proxy;
    table_view_shortcuts_->setModel(proxy_model_);
    connect(le_search_, &QLineEdit::textChanged, proxy, &ShortcutsFilterProxy::set_needle);

    connect(table_view_shortcuts_, &QTableView::doubleClicked, this,
            [this](const QModelIndex& idx) {
                if (idx.column() != ShortcutsViewModel::Column::ColKeySequence) {
                    return;
                }
                const QString id = idx.data(ShortcutsViewModel::RoleCommandId).toString();
                if (id.isEmpty()) {
                    return;
                }
                KeyboardInputReadDialog diag(this);
                if (diag.exec() != QDialog::Accepted) {
                    return;
                }
                emit sgn_rebind_requested(id, diag.key_sequence());
            });
}

void ShortcutsPanel::closeEvent(QCloseEvent* event)
{
    cfg_mgr_->write_sub_config(ShortcutsPanel::config_sub_key(), this->save_to_json());
    QWidget::closeEvent(event);
}

QListWidgetItem* ShortcutsPanel::get_list_item()
{
    if (!list_item_) {
        list_item_ = new QListWidgetItem(tr("Shortctus"));
    }
    return list_item_;
}

void ShortcutsPanel::set_view_model(QAbstractTableModel* model)
{
    proxy_model_->setSourceModel(model);
    table_view_shortcuts_->setModel(proxy_model_);
    // 键位文本会随改键变长("S" -> "Ctrl+Shift+Alt+F12"), 内容变化后重算列宽
    connect(model, &QAbstractItemModel::dataChanged, table_view_shortcuts_,
            &QTableView::resizeColumnsToContents);
    connect(model, &QAbstractItemModel::modelReset, table_view_shortcuts_,
            &QTableView::resizeColumnsToContents);
    table_view_shortcuts_->resizeColumnsToContents();
}

void ShortcutsPanel::set_draft_state(bool pending, bool conflict)
{
    btn_apply_->setEnabled(pending && !conflict);
    btn_apply_->setToolTip(conflict ? tr("Resolve key conflicts before applying")
                                    : tr("Apply the pending key changes"));
}

void ShortcutsPanel::load_from_json(const QJsonObject& json)
{
    const QByteArray geometry = QByteArray::fromBase64(json.value("geometry").toString().toUtf8());
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
}

QJsonObject ShortcutsPanel::save_to_json()
{
    QJsonObject obj;
    obj["geometry"] = QString::fromUtf8(saveGeometry().toBase64());
    return obj;
}

QString ShortcutsPanel::config_sub_key()
{
    return "shortcuts_panel";
}
