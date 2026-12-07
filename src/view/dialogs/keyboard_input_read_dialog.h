#pragma once

class QPushButton;
class QWidget;
class QLineEdit;
class QLabel;
class QVBoxLayout;
class QHBoxLayout;

#include <QDialog>
#include <QKeySequence>
#include <QObject>

/// @brief 获取按键输入并输出 QKeySequence, 不考虑支持 emacs 风格的连续快捷键序列
/// @note `Esc`取消应用并关闭对话框; `Enter`应用此前的输入
class KeyboardInputReadDialog : public QDialog
{
    Q_OBJECT
public:
    explicit KeyboardInputReadDialog(QWidget* parent = nullptr);

    [[nodiscard]] QKeySequence key_sequence() const;

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    QLineEdit* le_display_     = nullptr;
    QLabel* lb_hint_           = nullptr;

    QPushButton* btn_ok_       = nullptr;
    QPushButton* btn_cancel_   = nullptr;
    QHBoxLayout* hbl_buttons_  = nullptr;

    QVBoxLayout* vbl_main_     = nullptr;

    QKeySequence key_sequence_ = {};
};
