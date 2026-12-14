#include "display.h"

#include "core/utils/meta.hpp"

#include <QMessageBox>
#include <QSignalBlocker>

#include <utility>

DisplayWidget::DisplayWidget(QString pattern, QWidget* parent) :
    QWidget(parent), pattern_(std::move(pattern))
{
    init_ui();
    init_connections();
    refresh_preview();
}

QListWidgetItem* DisplayWidget::get_title_item()
{
    if (title_item_ == nullptr) {
        title_item_ = new QListWidgetItem(tr("Display"));
    }
    return title_item_;
}

void DisplayWidget::init_ui()
{
    lb_pattern_ = new QLabel(tr("Title / tray pattern:"), this);
    le_pattern_ = new QLineEdit(pattern_, this);
    le_pattern_->setClearButtonEnabled(true);
    btn_apply_pattern_ = new QPushButton(tr("Apply"), this);

    hbl_pattern_       = new QHBoxLayout();
    hbl_pattern_->addWidget(lb_pattern_);
    hbl_pattern_->addWidget(le_pattern_, 1);
    hbl_pattern_->addWidget(btn_apply_pattern_);

    lb_preview_ = new QLabel(this);
    lb_preview_->setWordWrap(true);
    lb_preview_->setTextInteractionFlags(Qt::TextSelectableByMouse);

    lb_help_ = new QLabel(help_text(), this);
    lb_help_->setWordWrap(true);
    lb_help_->setTextFormat(Qt::RichText);

    vbl_main_ = new QVBoxLayout(this);
    vbl_main_->addLayout(hbl_pattern_);
    vbl_main_->addWidget(lb_preview_);
    vbl_main_->addSpacing(8);
    vbl_main_->addWidget(lb_help_);
    vbl_main_->addStretch();
    setLayout(vbl_main_);
}

void DisplayWidget::init_connections()
{
    connect(btn_apply_pattern_, &QPushButton::clicked, this, &DisplayWidget::apply_pattern);
    connect(le_pattern_, &QLineEdit::returnPressed, this, &DisplayWidget::apply_pattern);
    // 输入即预览(不立即保存, 仅在点击 Apply/回车后才生效)
    connect(le_pattern_, &QLineEdit::textChanged, this,
            [this](const QString&) { refresh_preview(); });
}

void DisplayWidget::set_pattern(const QString& pattern)
{
    pattern_ = pattern;
    if (le_pattern_->text() != pattern) {
        const QSignalBlocker blocker(le_pattern_);
        le_pattern_->setText(pattern);
    }
    refresh_preview();
}

void DisplayWidget::set_preview_provider(PreviewProvider provider)
{
    preview_provider_ = std::move(provider);
    refresh_preview();
}

bool DisplayWidget::validate_pattern(const QString& pattern)
{
    // 语法本身不会失败(未闭合的 ${ 与无法识别的属性都按字面量处理),
    // 因此"校验"= 所有占位符都指向已知属性; 未知属性会让用户以为会展开却不生效。
    return utils::meta::parse_pattern(pattern).unknown_properties.isEmpty();
}

void DisplayWidget::refresh_preview()
{
    const QString pattern = le_pattern_->text();
    if (pattern.trimmed().isEmpty()) {
        lb_preview_->setText(tr("Preview: (empty) — the player name will be shown"));
        return;
    }

    const auto parsed = utils::meta::parse_pattern(pattern);
    if (!parsed.unknown_properties.isEmpty()) {
        lb_preview_->setText(tr("Preview: <b>invalid</b> — unknown property: %1")
                                 .arg(parsed.unknown_properties.join(QStringLiteral(", "))));
        return;
    }

    const QString text = preview_provider_ ? preview_provider_(pattern)
                                           : utils::meta::format_pattern(pattern, TrackMetaData{});
    lb_preview_->setText(tr("Preview: %1").arg(text.toHtmlEscaped()));
    lb_preview_->setTextFormat(Qt::RichText);
}

void DisplayWidget::apply_pattern()
{
    const QString pattern = le_pattern_->text();
    if (!DisplayWidget::validate_pattern(pattern)) {
        const QStringList unknown = utils::meta::parse_pattern(pattern).unknown_properties;
        QMessageBox::warning(
            this, tr("Display Pattern Error"),
            tr("Unknown property: %1\n\nValid properties: %2")
                .arg(unknown.join(QStringLiteral(", ")),
                     utils::meta::pattern_property_names().join(QStringLiteral(", "))));
        return;
    }
    pattern_ = pattern;
    emit sgn_pattern_changed(pattern);
}

QString DisplayWidget::help_text()
{
    const QStringList props = utils::meta::pattern_property_names();
    return tr("<b>Syntax</b><br>"
              "<code>${property}</code> is replaced by the current track's value; "
              "everything else is kept as-is. Property names are case-insensitive and "
              "<code>_</code>/<code>-</code>/space are ignored.<br>"
              "Use <code>$$</code> for a literal <code>$</code>; unknown or unclosed "
              "placeholders are printed literally.<br><br>"
              "<b>Properties</b><br>"
              "<code>%1</code><br><br>"
              "<b>Examples</b><br>"
              "<code>${title} - ${artist}</code><br>"
              "<code>${artist} · ${album} · ${title} — WusicPlayer</code>")
        .arg(props.join(QStringLiteral("</code>, <code>")));
}
