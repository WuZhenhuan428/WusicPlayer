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

class ShortcutsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ShortcutsPanel(ConfigManager* cfg_mgr, QWidget* parent = nullptr);

    void set_view_model(QAbstractTableModel* model);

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
    // 携带 ActionId 而非 QModelIndex: 行序由模型决定, 不能用行号反推动作
    void sgn_rebind_requested(ShortcutActionId action_id, const QKeySequence& target);

private:
    QLabel* lb_search_;
    QLineEdit* le_search_;
    QTableView* table_view_shortcuts_;
    QPushButton* btn_apply_;
    QPushButton* btn_default_;
    QPushButton* btn_restore_;
    QHBoxLayout* hbl_search_line_;
    QHBoxLayout* hbl_buttom_;
    QVBoxLayout* vbl_main_;

    QListWidgetItem* list_item_ = nullptr;

    ConfigManager* cfg_mgr_;
};
