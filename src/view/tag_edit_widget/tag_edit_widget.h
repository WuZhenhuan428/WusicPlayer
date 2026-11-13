#pragma once

#include "core/types.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPushButton>
#include <QStandardItemModel>
#include <QString>
#include <QTableView>
#include <QVBoxLayout>
#include <QWidget>

class TagEditWidget : public QWidget
{
    Q_OBJECT

public:
    /**  TrackMetaData只包含播放器需要的项目，作为tag编辑工具需要解析所有的元数据
     *  meta: 主要使用filepath
     *  tid: 用于写回时定位
     */
    explicit TagEditWidget(const TrackMetaData& meta, EntryId tid, QWidget* parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private: // methods
    void init_ui();
    void init_ui_properties(const QString& filepath);
    void init_connections();
    void init_table_model(const TrackMetaData& meta);

    void handle_save_tags();
    void handle_show_menu(const QPoint& pos);

    static QString key_to_name(const QString& key);
    static QString name_to_key(const QString& name);

    void handle_edit_item(QModelIndex index);
    void handle_delete_item(QModelIndex index);
    void handle_add_new_field();

signals:
    void sgn_save_tags(QMap<QString, QStringList> tags, EntryId tid);

private: // data structure
    QStandardItemModel* table_model_ = nullptr;
    QMap<QString, QStringList> meta_buffer_;
    EntryId tid_;

private: // ui widgets
    QVBoxLayout* vbl_main_;

    QHBoxLayout* hbl_filepath_;
    QLabel* lb_filepath_;
    QLineEdit* le_filepath_;

    QTableView* table_metadata_;
    QHBoxLayout* hbl_buttons_;
    QPushButton* btn_help_;
    QPushButton* btn_ok_;
    QPushButton* btn_cancel_;
};
