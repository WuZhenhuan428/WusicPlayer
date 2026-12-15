#include "view/tag_edit_widget/tag_edit_widget.h"

#include "core/utils/audio.hpp"
#include "new_tag_item_dialog.h"
#include "view/dialogs/text_editor_dialog.h"

#include <QAction>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QModelIndex>
#include <QObject>
#include <QPoint>
#include <QRegularExpression>
#include <QSet>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("tag_edit_widget", {"console", "gui"});
} // namespace

// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
TagEditWidget::TagEditWidget(const TrackMetaData& meta, EntryId tid, QWidget* parent) :
    QWidget(parent), tid_(tid)
{
    this->init_ui();
    this->init_ui_properties(meta.filepath);
    this->init_connections();
    this->init_table_model(meta);
}

void TagEditWidget::init_ui()
{
    hbl_filepath_ = new QHBoxLayout();
    lb_filepath_  = new QLabel(tr("Location: "), this);
    le_filepath_  = new QLineEdit(this);
    hbl_filepath_->addWidget(lb_filepath_);
    hbl_filepath_->addWidget(le_filepath_);

    table_metadata_ = new QTableView(this);

    btn_help_       = new QPushButton(tr("Help"), this);
    btn_ok_         = new QPushButton(tr("OK"), this);
    btn_cancel_     = new QPushButton(tr("Cancel"), this);
    hbl_buttons_    = new QHBoxLayout();
    hbl_buttons_->addWidget(btn_help_);
    hbl_buttons_->addStretch();
    hbl_buttons_->addWidget(btn_ok_);
    hbl_buttons_->addWidget(btn_cancel_);

    vbl_main_ = new QVBoxLayout();
    vbl_main_->addLayout(hbl_filepath_);
    vbl_main_->addWidget(table_metadata_);
    vbl_main_->addLayout(hbl_buttons_);

    this->setLayout(vbl_main_);

    this->setMinimumSize(800, 600);
}

void TagEditWidget::init_ui_properties(const QString& filepath)
{
    le_filepath_->setText(filepath);
    le_filepath_->setReadOnly(true);

    table_metadata_->horizontalHeader()->setStretchLastSection(true);
    table_metadata_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_metadata_->setContextMenuPolicy(Qt::CustomContextMenu);
    table_metadata_->verticalHeader()->setVisible(false);
}

void TagEditWidget::init_connections()
{
    connect(btn_help_, &QPushButton::clicked, this, [this]() {
        QMessageBox* msb = new QMessageBox(this);
        msb->setWindowTitle(tr("Help"));
        msb->setText(tr("This is help message box"));
        msb->setIcon(QMessageBox::Icon::Information);
        msb->setStandardButtons(QMessageBox::Ok);
        msb->setAttribute(Qt::WA_DeleteOnClose);
        msb->show();
    });
    connect(btn_cancel_, &QPushButton::clicked, this, &QWidget::close);
    connect(btn_ok_, &QPushButton::clicked, this, &TagEditWidget::handle_save_tags);

    connect(table_metadata_, &QTableView::customContextMenuRequested, this,
            &TagEditWidget::handle_show_menu);
}

void TagEditWidget::handle_show_menu(const QPoint& pos)
{
    QModelIndex index = this->table_metadata_->indexAt(pos);
    QMenu menu(this);
    if (index.isValid()) {                                   // right click on item: edit or delete
        index               = index.sibling(index.row(), 1); // move to value

        QAction* act_edit   = menu.addAction(tr("Edit"));
        QAction* act_delete = menu.addAction(tr("Delete"));

        connect(act_edit, &QAction::triggered, this, [this, index]() { handle_edit_item(index); });
        connect(act_delete, &QAction::triggered, this,
                [this, index]() { handle_delete_item(index); });
    }

    // all cases:
    QAction* act_add = menu.addAction(tr("Add new field"));

    connect(act_add, &QAction::triggered, this, [this]() { handle_add_new_field(); });
    menu.exec(this->table_metadata_->viewport()->mapToGlobal(pos));
}

void TagEditWidget::handle_save_tags()
{
    if (!table_model_) {
        logger->debug("[TagEdit]: table_model does not exist!");
        return;
    }

    QMap<QString, QStringList> tag_buffer;
    QSet<QString> current_keys;
    for (int row = 0; row < table_model_->rowCount(); ++row) {
        QModelIndex prop_index  = table_model_->index(row, 0);
        QModelIndex value_index = table_model_->index(row, 1);

        QString prop_str        = table_model_->data(prop_index, Qt::UserRole + 1).toString();
        if (prop_str.isEmpty()) {
            prop_str = table_model_->data(prop_index).toString();
        }

        const QString tag_key = name_to_key(prop_str);
        if (tag_key.isEmpty()) {
            continue;
        }

        current_keys.insert(tag_key);

        QString value_str       = table_model_->data(value_index).toString();
        const QStringList parts = value_str.split(QRegularExpression("[,;]"), Qt::SkipEmptyParts);
        QStringList values;
        values.reserve(parts.size());
        for (const QString& item : parts) {
            const QString trimmed = item.trimmed();
            if (!trimmed.isEmpty()) {
                values << trimmed;
            }
        }

        tag_buffer.insert(tag_key, values);
    }

    // Explicitly submit removed keys so writeback can erase them from file tags.
    QSet<QString> original_keys;
    for (auto it = meta_buffer_.constBegin(); it != meta_buffer_.constEnd(); ++it) {
        const QString key = name_to_key(it.key());
        if (!key.isEmpty()) {
            original_keys.insert(key);
        }
    }

    const QSet<QString> deleted_keys = original_keys - current_keys;
    for (const QString& key : deleted_keys) {
        tag_buffer.insert(key, QStringList{});
    }

    emit sgn_save_tags(tag_buffer, tid_);
    this->close();
}

void TagEditWidget::handle_edit_item(QModelIndex index)
{
    if (!table_model_ || !index.isValid()) {
        return;
    }

    const QModelIndex prop_index  = index.sibling(index.row(), 0);
    const QModelIndex value_index = index.sibling(index.row(), 1);

    QString prop_key              = table_model_->data(prop_index, Qt::UserRole + 1).toString();
    if (prop_key.isEmpty()) {
        prop_key = table_model_->data(prop_index, Qt::DisplayRole).toString();
    }

    if (name_to_key(prop_key) == "LYRICS") {
        const QString text       = table_model_->data(value_index, Qt::DisplayRole).toString();

        TextEditorDialog* dialog = new TextEditorDialog(text, this);
        dialog->setWindowFlag(Qt::Window, true);
        dialog->setWindowTitle(tr("Edit Lyrics"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);

        connect(dialog, &TextEditorDialog::sgn_text, this,
                [this, value_index](const QString& new_text) {
                    table_model_->setData(value_index, new_text, Qt::DisplayRole);
                });

        dialog->show();
        dialog->raise();
        dialog->activateWindow();
        return;
    }

    table_metadata_->edit(value_index);
}

void TagEditWidget::handle_delete_item(QModelIndex index)
{
    this->table_model_->removeRow(index.row());
    this->table_metadata_->update();
}

void TagEditWidget::handle_add_new_field()
{
    // open a new dialog, select a default property.
    // if select `other`, then input title in a QLineEdit
    // then press `OK` button to create new item
    QStringList list;
    for (int i = 0; i < table_model_->rowCount(); ++i) {
        QString key = name_to_key(table_model_->item(i)->data().toString());
        list << key;
        // qDebug() << key; // OK
    }
    NewTagItemDialog* widget = new NewTagItemDialog(list, this);

    widget->setWindowFlag(Qt::Window, true);
    widget->setWindowTitle(tr("Add New Tag Item"));
    widget->setAttribute(Qt::WA_DeleteOnClose);

    connect(widget, &NewTagItemDialog::sgn_result, this,
            [this](const QPair<QString, QString>& result) {
                if (!table_model_) {
                    return;
                }

                const QString key = name_to_key(result.first);
                if (key.isEmpty()) {
                    return;
                }

                for (int row = 0; row < table_model_->rowCount(); ++row) {
                    const QString existing_key =
                        name_to_key(table_model_->item(row, 0)->data(Qt::UserRole + 1).toString());
                    if (existing_key == key) {
                        return;
                    }
                }

                QStandardItem* prop = new QStandardItem(key_to_name(key));
                prop->setData(key, Qt::UserRole + 1);
                prop->setEditable(false);

                QStandardItem* value = new QStandardItem(result.second);

                const int row        = table_model_->rowCount();
                table_model_->setItem(row, 0, prop);
                table_model_->setItem(row, 1, value);

                QModelIndex value_index = table_model_->index(row, 1);
                table_metadata_->setCurrentIndex(value_index);
                table_metadata_->scrollTo(value_index, QAbstractItemView::PositionAtCenter);
            });

    widget->show();
    widget->raise();
    widget->activateWindow();
}

void TagEditWidget::init_table_model(const TrackMetaData& meta)
{
    meta_buffer_.clear();
    meta_buffer_     = utils::audio::parse_meta_to_map(meta.filepath);

    auto first_value = [&](std::initializer_list<QString> keys) -> QString {
        for (const QString& key : keys) {
            const QStringList values = meta_buffer_.value(key);
            if (!values.isEmpty()) {
                return values.first().trimmed();
            }
        }
        return {};
    };

    if (!table_model_) {
        table_model_ = new QStandardItemModel(this);
    }
    table_model_->clear();

    table_model_->setColumnCount(2);
    table_model_->setHeaderData(0, Qt::Horizontal, tr("Property"));
    table_model_->setHeaderData(1, Qt::Horizontal, tr("Value"));

    this->table_metadata_->setModel(table_model_);
    // 模型挂上视图后再设置列宽模式, 否则表头尚无 section 会触发 QHeaderView 断言
    table_metadata_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    this->table_metadata_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft);

    int index = 0;
    for (auto it = meta_buffer_.begin(); it != meta_buffer_.end(); ++it) {
        QStandardItem* prop = new QStandardItem(key_to_name(it.key()));
        prop->setData(it.key(), Qt::UserRole + 1);
        prop->setEditable(false);
        QStandardItem* value = new QStandardItem(first_value({it.key()}));
        table_model_->setItem(index, 0, prop);
        table_model_->setItem(index, 1, value);
        index++;
    }
}

QString TagEditWidget::key_to_name(const QString& key)
{
    /* key = TagLib property, value = name (QString) */
    static QMap<QString, QString> map = {
        {"ALBUM", tr("Album")},
        {"ALBUMARTIST", tr("Album artist")},
        {"ARTIST", tr("Artist")},
        {"COMMENT", tr("Comment")},
        {"COMPOSER", tr("Composer")},
        {"DATE", tr("Date")},
        {"DISCNUMBER", tr("Disc number")},
        {"GENRE", tr("Genre")},
        {"LANGUAGE", tr("Language")},
        {"LENGTH", tr("Length")},
        {"LYRICS", tr("Lyrics")},
        {"TITLE", tr("Title")},
        {"TRACKNUMBER", tr("Track number")},
    };

    if (map.contains(key)) {
        return map.value(key);
    }
    return QString("<%1>").arg(key);
}

QString TagEditWidget::name_to_key(const QString& name)
{
    QString trimmed = name.trimmed();
    if (trimmed.startsWith('<') && trimmed.endsWith('>') && trimmed.size() > 2) {
        trimmed = trimmed.mid(1, trimmed.size() - 2);
    }
    QString normalized;
    normalized.reserve(trimmed.size());
    for (const QChar& ch : trimmed) {
        if (ch == '_' || ch == '-' || ch == ' ') {
            continue;
        }
        normalized.append(ch.toUpper());
    }
    return normalized;
}

void TagEditWidget::keyPressEvent(QKeyEvent* event)
{
    switch (event->key()) {
    case Qt::Key_Escape:
        this->close();
        break;
    default:
        break;
    }
}
