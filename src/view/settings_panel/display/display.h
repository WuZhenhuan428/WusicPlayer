#pragma once

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidgetItem>
#include <QPushButton>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>

/**
 * @brief 设置面板 "Display" 页: 编辑窗口标题 / 托盘提示的 pattern。
 *
 * 只负责输入、校验与提示; 真正的持久化与应用由 DisplayTextService 完成
 * (通过 sgn_pattern_changed 上抛)。
 */
class DisplayWidget : public QWidget
{
    Q_OBJECT
public:
    explicit DisplayWidget(QString pattern, QWidget* parent = nullptr);

    [[nodiscard]] QListWidgetItem* get_title_item();

    /// 外部(服务)回灌当前生效的 pattern, 不触发 sgn_pattern_changed
    void set_pattern(const QString& pattern);

    /// 供预览标签使用: 把 pattern 格式化为示例文本; 未注入时预览为空
    using PreviewProvider = std::function<QString(const QString& pattern)>;
    void set_preview_provider(PreviewProvider provider);

    /// 所有占位符都能解析才算合法
    [[nodiscard]] static bool validate_pattern(const QString& pattern);

signals:
    void sgn_pattern_changed(const QString& pattern);

private:
    void init_ui();
    void init_connections();
    void refresh_preview();
    void apply_pattern();

    static QString help_text();

    QHBoxLayout* hbl_pattern_       = nullptr;
    QLabel* lb_pattern_             = nullptr;
    QLineEdit* le_pattern_          = nullptr;
    QPushButton* btn_apply_pattern_ = nullptr;

    QLabel* lb_preview_             = nullptr;
    QLabel* lb_help_                = nullptr;
    QVBoxLayout* vbl_main_          = nullptr;

    QListWidgetItem* title_item_    = nullptr;
    PreviewProvider preview_provider_;
    QString pattern_;
};
