#include "controller/qt_playlist_interaction.h"

#include <QFileDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>

QtPlaylistInteraction::QtPlaylistInteraction(QWidget* parent) : parent_(parent) {}

bool QtPlaylistInteraction::confirm(const QString& title, const QString& text)
{
    return QMessageBox::question(parent_, title, text, QMessageBox::Yes | QMessageBox::No) ==
           QMessageBox::Yes;
}

void QtPlaylistInteraction::warn(const QString& title, const QString& text)
{
    QMessageBox::warning(parent_, title, text);
}

QStringList QtPlaylistInteraction::pick_open_files(const QString& title, const QString& filter)
{
    return QFileDialog::getOpenFileNames(parent_, title, QString(), filter);
}

QString QtPlaylistInteraction::pick_open_file(const QString& title, const QString& filter)
{
    return QFileDialog::getOpenFileName(parent_, title, QString(), filter);
}

QString QtPlaylistInteraction::pick_directory(const QString& title)
{
    return QFileDialog::getExistingDirectory(
        parent_, title, QString(), QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
}

QString QtPlaylistInteraction::pick_save_file(const QString& title, const QString& filter)
{
    QFileDialog dialog(parent_);
    dialog.setWindowTitle(title);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilters(QStringList() << filter);
    if (!dialog.exec()) {
        return {};
    }
    const QStringList selected = dialog.selectedFiles();
    return selected.isEmpty() ? QString() : selected.first();
}

std::optional<QString> QtPlaylistInteraction::ask_text(const QString& title, const QString& prompt,
                                                       const QString& initial)
{
    bool ok      = false;
    QString name = QInputDialog::getText(parent_, title, prompt, QLineEdit::Normal, initial, &ok);
    if (!ok) {
        return std::nullopt;
    }
    return name;
}

std::optional<AddFilePolicy> QtPlaylistInteraction::ask_add_policy(const QString& title,
                                                                   const QString& text)
{
    const auto btn = QMessageBox::question(parent_, title, text,
                                           QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
                                           QMessageBox::Yes);
    if (btn == QMessageBox::Yes) {
        return AddFilePolicy::ImportToLibrary;
    }
    if (btn == QMessageBox::No) {
        return AddFilePolicy::KeepExternal;
    }
    return std::nullopt;
}
