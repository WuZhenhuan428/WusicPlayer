#include "view/playlist/playlist_widgets.h"

#include "core/utils/font.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
/// DSL 语法参考摘要(Help 按钮弹窗内容)。
QString dsl_help_text()
{
    return QStringLiteral("WusicPlayer 排序/分类 DSL 语法参考\n"
                          "==================================\n"
                          "三小节(可任意组合, 各至多一次):\n"
                          "    sort   { ... }   多键排序\n"
                          "    group  { ... }   多级分组(按属性值, 与 bucket 互斥)\n"
                          "    bucket { ... }   条件分类(if/elif/else)\n"
                          "\n"
                          "属性(大小写无关, 直接引用):\n"
                          "    title artist album album_artist genre composer comment lyrics\n"
                          "    encoder date filename filepath directory extension\n"
                          "    year track disc disc_total duration bitrate start_at index missing\n"
                          "\n"
                          "sort/group 子句(行或分号分隔):\n"
                          "    artist asc nulls last\n"
                          "    year desc\n"
                          "\n"
                          "bucket 分支:\n"
                          "    if year >= 2010 and genre == \"摇滚\" then \"现代\"\n"
                          "    elif duration < 180 then \"短\"\n"
                          "    else \"其他\"\n"
                          "\n"
                          "表达式运算符: == != < <= > >=  and or not  + - * / %  ? :\n"
                          "函数: contains(s, sub) starts_with(s, pre) ends_with(s, suf)\n"
                          "      matches(s, regex) in(v, a, b, ...) len(s) upper(s) lower(s)\n"
                          "\n"
                          "示例:\n"
                          "    sort { artist asc nulls last; year desc; title asc }\n"
                          "    bucket {\n"
                          "        if year < 1990 then \"90前\"\n"
                          "        elif year < 2010 then \"90-00s\"\n"
                          "        else \"10后\"\n"
                          "    }\n"
                          "    group { genre asc; album }");
}
} // namespace

// ==== WSortTypeSetDialog ==== //
WSortTypeSetDialog::WSortTypeSetDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Sort / Group Rules (DSL)"));

    lb_prompt_      = new QLabel(tr("Input sorting / grouping expression (DSL):"));
    txt_expression_ = new QTextEdit(this);
    txt_expression_->setMinimumHeight(140);
    txt_expression_->setLineWrapMode(QTextEdit::WidgetWidth);
    // 获取系统等宽字体
    QFont mono = utils::font::get_system_mono_font();
    txt_expression_->setFont(mono);

    btn_enter_  = new QPushButton(tr("OK"));
    btn_cancel_ = new QPushButton(tr("Cancel"));
    btn_help_   = new QPushButton(tr("Syntax Reference"));
    hbl_prompt_ = new QHBoxLayout();
    hbl_btn_    = new QHBoxLayout();

    vbl_main_   = new QVBoxLayout();

    connect(btn_enter_, &QPushButton::clicked, this, &QDialog::accept);
    connect(btn_cancel_, &QPushButton::clicked, this, &QDialog::reject);
    connect(btn_help_, &QPushButton::clicked, this, [this, mono]() {
        QDialog* dlg = new QDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setWindowTitle(tr("DSL Syntax Reference"));
        auto* te = new QTextEdit(dlg);
        te->setPlainText(dsl_help_text());
        te->setReadOnly(true);
        te->setLineWrapMode(QTextEdit::NoWrap);
        te->setFont(mono);
        auto* btn_close = new QPushButton(tr("Close"), dlg);
        connect(btn_close, &QPushButton::clicked, dlg, &QDialog::accept);
        auto* vbl = new QVBoxLayout(dlg);
        vbl->addWidget(te);
        vbl->addWidget(btn_close, 0, Qt::AlignRight);
        dlg->resize(600, 800);
        dlg->show(); // 非模态
        dlg->raise();
    });

    hbl_prompt_->addWidget(lb_prompt_);
    hbl_prompt_->addStretch();

    hbl_btn_->addWidget(btn_help_);
    hbl_btn_->addStretch();
    hbl_btn_->addWidget(btn_enter_);
    hbl_btn_->addWidget(btn_cancel_);

    vbl_main_->addSpacing(5);
    vbl_main_->addLayout(hbl_prompt_);
    vbl_main_->addWidget(txt_expression_, 1);
    vbl_main_->addSpacing(5);
    vbl_main_->addLayout(hbl_btn_);

    this->setLayout(vbl_main_);
    this->resize(560, 280);
}

// ==== WInsertColumnDialog ==== //

namespace
{
/// 可插入的列字段: 显示名(随语言) + 排序字段。
/// 注意: 字段值直接取自 SortType, 不能依赖显示文本反查(文本会被翻译)。
QVector<QPair<QString, SortType>> column_type_items()
{
    return {
        {WInsertColumnDialog::tr("Title"), SortType::Title},
        {WInsertColumnDialog::tr("Artist"), SortType::Artist},
        {WInsertColumnDialog::tr("Album"), SortType::Album},
        {WInsertColumnDialog::tr("Album Artist"), SortType::AlbumArtist},
        {WInsertColumnDialog::tr("Genre"), SortType::Genre},
        {WInsertColumnDialog::tr("Composer"), SortType::Composer},
        {WInsertColumnDialog::tr("Year"), SortType::Year},
        {WInsertColumnDialog::tr("Track"), SortType::TrackNumber},
        {WInsertColumnDialog::tr("Disc"), SortType::DiscNumber},
        {WInsertColumnDialog::tr("Duration"), SortType::Duration},
        {WInsertColumnDialog::tr("Bitrate"), SortType::Bitrate},
        {WInsertColumnDialog::tr("Filename"), SortType::Filename},
        {WInsertColumnDialog::tr("Directory"), SortType::Directory},
    };
}
} // namespace

WInsertColumnDialog::WInsertColumnDialog(const QString& title, QWidget* parent) : QDialog(parent)
{
    this->setWindowTitle(title);

    // index
    lb_index_ = new QLabel(tr("Index:"));
    le_index_ = new QLineEdit(this);
    le_index_->setText(QString::number(min_index_));
    hbl_index_ = new QHBoxLayout();
    hbl_index_->addWidget(lb_index_);
    hbl_index_->addWidget(le_index_);

    // input title
    lb_title_  = new QLabel(tr("Title:"));
    le_title_  = new QLineEdit(this);
    hbl_title_ = new QHBoxLayout();
    hbl_title_->addWidget(lb_title_);
    hbl_title_->addWidget(le_title_);

    // choose type
    lb_type_  = new QLabel(tr("Type:"));
    cb_type_  = new QComboBox();
    hbl_type_ = new QHBoxLayout();
    hbl_type_->addWidget(lb_type_);
    hbl_type_->addWidget(cb_type_);

    for (const auto& [label, type] : column_type_items()) {
        cb_type_->addItem(label, static_cast<int>(type));
    }

    // button
    btn_ok_     = new QPushButton(tr("OK"));
    btn_cancel_ = new QPushButton(tr("Cancel"));
    hbl_btn_    = new QHBoxLayout();
    hbl_btn_->addStretch();
    hbl_btn_->addWidget(btn_ok_);
    hbl_btn_->addWidget(btn_cancel_);

    // hint(索引可手动指定, 这里只提示允许范围)
    lb_hint_  = new QLabel(this);

    // main layout
    vbl_main_ = new QVBoxLayout();
    vbl_main_->addLayout(hbl_index_);
    vbl_main_->addLayout(hbl_title_);
    vbl_main_->addLayout(hbl_type_);
    vbl_main_->addStretch();
    vbl_main_->addWidget(lb_hint_);
    vbl_main_->addLayout(hbl_btn_);
    this->setLayout(vbl_main_);

    connect(cb_type_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (cb_type_ != nullptr && le_title_ != nullptr) {
            this->le_title_->setText(cb_type_->itemText(index));
        }
    });
    this->le_title_->setText(cb_type_->itemText(cb_type_->currentIndex()));
    update_hint();

    connect(btn_ok_, &QPushButton::clicked, this, [this]() {
        bool ok         = false;
        qlonglong value = le_index_ ? le_index_->text().toLongLong(&ok) : -1;
        if (!ok || value < min_index_ || value > max_index_) {
            QMessageBox::warning(
                this, tr("Invalid index"),
                tr("Index must be within %1 .. %2.").arg(min_index_).arg(max_index_));
            return;
        }
        accept();
    });
    connect(btn_cancel_, &QPushButton::clicked, this, &QDialog::reject);
}

void WInsertColumnDialog::update_hint()
{
    if (lb_hint_ != nullptr) {
        lb_hint_->setText(tr("Allowed index range: %1 .. %2").arg(min_index_).arg(max_index_));
    }
}

void WInsertColumnDialog::set_index(int index)
{
    if (le_index_) {
        const int clamped = std::clamp(index, min_index_, max_index_);
        le_index_->setText(QString::number(clamped));
    }
}

void WInsertColumnDialog::set_index_range(int min_index, int max_index)
{
    min_index_ = std::max(0, min_index);
    max_index_ = std::max(min_index_, max_index);
    update_hint();
}

int WInsertColumnDialog::index() const
{
    bool ok   = false;
    int value = le_index_ ? le_index_->text().toInt(&ok) : -1;
    if (!ok) {
        return min_index_;
    }
    return std::clamp(value, min_index_, max_index_);
}

TableColumn WInsertColumnDialog::get_rule()
{
    TableColumn retval;
    retval.header_name = le_title_->text();
    if (cb_type_ != nullptr && cb_type_->currentIndex() >= 0) {
        retval.sort_type = static_cast<SortType>(cb_type_->currentData().toInt());
    } else {
        retval.sort_type = SortType::NotSorted;
    }
    return retval;
}

// ==== WColumnIndexDialog ==== //
WColumnIndexDialog::WColumnIndexDialog(const QString& title, const QString& prompt,
                                       QWidget* parent) : QDialog(parent)
{
    setWindowTitle(title);
    lb_prompt_ = new QLabel(prompt);
    txt_index_ = new QLineEdit(this);
    txt_index_->setText(QString::number(min_index_));
    hbl_index_ = new QHBoxLayout();
    hbl_index_->addWidget(lb_prompt_);
    hbl_index_->addWidget(txt_index_);

    btn_ok_     = new QPushButton(tr("OK"));
    btn_cancel_ = new QPushButton(tr("Cancel"));
    hbl_btn_    = new QHBoxLayout();
    hbl_btn_->addStretch();
    hbl_btn_->addWidget(btn_ok_);
    hbl_btn_->addWidget(btn_cancel_);

    lb_hint_  = new QLabel(this);

    vbl_main_ = new QVBoxLayout();
    vbl_main_->addLayout(hbl_index_);
    vbl_main_->addStretch();
    vbl_main_->addLayout(hbl_btn_);
    vbl_main_->addWidget(lb_hint_);
    setLayout(vbl_main_);
    update_hint();

    connect(btn_ok_, &QPushButton::clicked, this, [this]() {
        bool ok         = false;
        qlonglong value = txt_index_ ? txt_index_->text().toLongLong(&ok) : -1;
        if (!ok || value < min_index_ || value > max_index_) {
            QMessageBox::warning(
                this, tr("Invalid index"),
                tr("Index must be within %1 .. %2.").arg(min_index_).arg(max_index_));
            return;
        }
        accept();
    });
    connect(btn_cancel_, &QPushButton::clicked, this, &QDialog::reject);
}

void WColumnIndexDialog::update_hint()
{
    if (lb_hint_ != nullptr) {
        lb_hint_->setText(tr("Allowed index range: %1 .. %2").arg(min_index_).arg(max_index_));
    }
}

void WColumnIndexDialog::set_index(int index)
{
    if (txt_index_) {
        const int clamped = std::clamp(index, min_index_, max_index_);
        txt_index_->setText(QString::number(clamped));
    }
}

void WColumnIndexDialog::set_index_range(int min_index, int max_index)
{
    min_index_ = std::max(0, min_index);
    max_index_ = std::max(min_index_, max_index);
    update_hint();
}

int WColumnIndexDialog::index() const
{
    bool ok   = false;
    int value = txt_index_ ? txt_index_->text().toInt(&ok) : -1;
    if (!ok) {
        return min_index_;
    }
    return std::clamp(value, min_index_, max_index_);
}
