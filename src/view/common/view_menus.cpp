#include "view/common/view_menus.h"

#include "core/types.h"
#include "view/playlist/playlist_widgets.h"

#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QModelIndex>

namespace view_menus
{

QString context_text_at(const QModelIndex& index)
{
    if (!index.isValid()) {
        return {};
    }
    const QString text = index.data(Qt::DisplayRole).toString();
    if (!text.isEmpty() || index.column() == 0) {
        return text;
    }
    // 组节点只有第 0 列有文本(跨列显示), 其他列右键时回退
    return index.sibling(index.row(), 0).data(Qt::DisplayRole).toString();
}

QAction* add_copy_action(QMenu* menu, const QModelIndex& index, QWidget* parent)
{
    if (menu == nullptr) {
        return nullptr;
    }
    QAction* action = menu->addAction(QObject::tr("&Copy"));
    action->setEnabled(!context_text_at(index).isEmpty());
    QObject::connect(action, &QAction::triggered, parent, [index]() {
        const QString text = context_text_at(index);
        if (text.isEmpty()) {
            return;
        }
        if (QClipboard* board = QGuiApplication::clipboard()) {
            board->setText(text);
        }
    });
    return action;
}

void exec_column_edit_menu(QWidget* parent, QHeaderView* header, IColumnEditable* model,
                           const QPoint& pos)
{
    if (header == nullptr || model == nullptr) {
        return;
    }
    const int logical_index = header->logicalIndexAt(pos);
    if (logical_index < 0) {
        return;
    }

    const int pinned = model->pinned_column_count();
    const int count  = static_cast<int>(model->get_columns().size());

    QMenu menu(parent);
    QAction* act_insert = menu.addAction(QObject::tr("Insert Column"));
    QAction* act_rename = menu.addAction(QObject::tr("Rename"));
    QAction* act_remove = menu.addAction(QObject::tr("Remove"));
    // 固定列(如播放列表首列的"正在播放"标识)不允许插入到其之前或被删除
    act_remove->setEnabled(logical_index >= pinned && count > pinned);

    QObject::connect(act_insert, &QAction::triggered, parent,
                     [parent, model, logical_index, pinned, count]() {
                         WInsertColumnDialog dialog(QObject::tr("Insert Column"), parent);
                         dialog.set_index_range(pinned, count);
                         dialog.set_index(logical_index);
                         if (dialog.exec() == QDialog::Accepted) {
                             model->insert_column(dialog.index(), dialog.get_rule());
                         }
                     });

    QObject::connect(act_rename, &QAction::triggered, parent, [parent, model, logical_index]() {
        const auto& cols = model->get_columns();
        if (logical_index >= cols.size()) {
            return;
        }
        bool ok          = false;
        QString new_name = QInputDialog::getText(
            parent, QObject::tr("Rename column"), QObject::tr("Input new name for this column:"),
            QLineEdit::EchoMode::Normal, cols[logical_index].header_name, &ok);
        if (ok && !new_name.isEmpty()) {
            model->rename_column(logical_index, new_name);
        }
    });

    QObject::connect(act_remove, &QAction::triggered, parent,
                     [parent, model, logical_index, pinned, count]() {
                         WColumnIndexDialog dialog(QObject::tr("Remove column"),
                                                   QObject::tr("Column index to remove:"), parent);
                         dialog.set_index_range(pinned, count - 1);
                         dialog.set_index(logical_index);
                         if (dialog.exec() == QDialog::Accepted) {
                             model->remove_column(dialog.index());
                         }
                     });

    menu.exec(header->mapToGlobal(pos));
}

} // namespace view_menus
