#pragma once

#include "model/shortcuts_view_model/shortcuts_types.hpp"
#include <QCloseEvent>
#include <QHBoxLayout>

#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidgetItem>
#include <QModelIndex>
#include <QPushButton>
#include <QTableView>
#include <QWidget>

class QJsonObject;
class ConfigManager;
class QSortFilterProxyModel;

class ShortcutsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ShortcutsPanel(ConfigManager* cfg_mgr, QWidget* parent = nullptr);

    void set_view_model(QAbstractTableModel* model);
    /// 草稿状态: pending=有未提交改动; conflict=草稿内存在键位冲突
    void set_draft_state(bool pending, bool conflict);

    QListWidgetItem* get_list_item();

    void load_from_json(const QJsonObject& json);
    QJsonObject save_to_json();
    [[nodiscard]] static QString config_sub_key();

protected:
    void closeEvent(QCloseEvent* event) override;

signals:
    void sgn_apply_config();
    void sgn_default_config();
    void sgn_restore_config();
    // 携带命令 id 而非 QModelIndex: 行序由模型决定, 不能用行号反推命令
    void sgn_rebind_requested(const QString& id, const QKeySequence& target);

private:
    QLabel* lb_search_;
    QLineEdit* le_search_;
    QTableView* table_view_shortcuts_;
    QSortFilterProxyModel* proxy_model_;
    QPushButton* btn_apply_;
    QPushButton* btn_default_;
    QPushButton* btn_restore_;
    QHBoxLayout* hbl_search_line_;
    QHBoxLayout* hbl_buttom_;
    QVBoxLayout* vbl_main_;

    QListWidgetItem* list_item_ = nullptr;

    ConfigManager* cfg_mgr_;
};
