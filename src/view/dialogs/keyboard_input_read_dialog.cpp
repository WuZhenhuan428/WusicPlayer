#include "keyboard_input_read_dialog.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QString>
#include <QVBoxLayout>

KeyboardInputReadDialog::KeyboardInputReadDialog(QWidget* parent) : QDialog(parent)
{
    le_display_ = new QLineEdit(this);
    le_display_->setReadOnly(true);
    lb_hint_ = new QLabel(this);
    lb_hint_->setTextFormat(Qt::TextFormat::MarkdownText);
    lb_hint_->setText(tr("Press `Esc` to close this dialog, and press `Enter` to apply"));

    btn_ok_      = new QPushButton(tr("Apply"), this);
    btn_cancel_  = new QPushButton(tr("Cancel"), this);
    hbl_buttons_ = new QHBoxLayout();
    hbl_buttons_->addStretch();
    hbl_buttons_->addWidget(btn_ok_);
    hbl_buttons_->addWidget(btn_cancel_);

    vbl_main_ = new QVBoxLayout();
    vbl_main_->addWidget(le_display_);
    vbl_main_->addWidget(lb_hint_);
    vbl_main_->addLayout(hbl_buttons_);

    connect(btn_ok_, &QPushButton::clicked, this, [this]() { this->accept(); });
    connect(btn_cancel_, &QPushButton::clicked, this, [this]() { this->reject(); });

    this->setLayout(vbl_main_);
}

void KeyboardInputReadDialog::keyPressEvent(QKeyEvent* event)
{
    const int key                         = event->key();
    const Qt::KeyboardModifiers modifiers = event->modifiers();

    if (key == Qt::Key_Escape) {
        this->reject();
        this->close();
        return;
    }

    // Qt::Key_Return 表示主键盘区回车, Qt::Key_Enter 表示数字区回车, 此处统一拦截
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        this->accept();
        this->close();
        return;
    }

    this->key_sequence_ = QKeySequence(key | modifiers);
    this->le_display_->setText(this->key_sequence_.toString());
}

QKeySequence KeyboardInputReadDialog::key_sequence() const
{
    return this->key_sequence_;
}
