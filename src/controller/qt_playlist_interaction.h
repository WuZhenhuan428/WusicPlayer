#pragma once

#include "controller/playlist_interaction.h"

class QWidget;

/// 桌面端默认实现: QFileDialog / QMessageBox / QInputDialog
class QtPlaylistInteraction final : public PlaylistInteraction
{
public:
    explicit QtPlaylistInteraction(QWidget* parent = nullptr);

    [[nodiscard]] bool confirm(const QString& title, const QString& text) override;
    void warn(const QString& title, const QString& text) override;
    [[nodiscard]] QStringList pick_open_files(const QString& title, const QString& filter) override;
    [[nodiscard]] QString pick_open_file(const QString& title, const QString& filter) override;
    [[nodiscard]] QString pick_directory(const QString& title) override;
    [[nodiscard]] QString pick_save_file(const QString& title, const QString& filter) override;
    [[nodiscard]] std::optional<QString> ask_text(const QString& title, const QString& prompt,
                                                  const QString& initial) override;
    [[nodiscard]] std::optional<AddFilePolicy> ask_add_policy(const QString& title,
                                                              const QString& text) override;

private:
    QWidget* parent_ = nullptr;
};
