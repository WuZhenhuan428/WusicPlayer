#pragma once

#include "core/types.h"

#include <QString>
#include <QStringList>

#include <optional>

/**
 * @brief PlaylistController 的用户交互策略: 确认、选择文件/目录、询问文本与添加策略。
 *
 * 抽象出这些交互后, 控制器可以在 QCoreApplication 测试中注入桩来驱动,
 * 不依赖真实对话框或 QWidget。
 */
class PlaylistInteraction
{
public:
    PlaylistInteraction()                                                         = default;
    virtual ~PlaylistInteraction()                                                = default;
    PlaylistInteraction(const PlaylistInteraction&)                               = delete;
    PlaylistInteraction& operator=(const PlaylistInteraction&)                    = delete;
    PlaylistInteraction(PlaylistInteraction&&)                                    = delete;
    PlaylistInteraction& operator=(PlaylistInteraction&&)                         = delete;

    /// 是/否确认框; 返回 true 表示用户确认
    [[nodiscard]] virtual bool confirm(const QString& title, const QString& text) = 0;
    /// 警告提示
    virtual void warn(const QString& title, const QString& text)                  = 0;

    /// 选择多个文件; 取消返回空列表
    [[nodiscard]] virtual QStringList pick_open_files(const QString& title,
                                                      const QString& filter)      = 0;
    /// 选择单个文件; 取消返回空
    [[nodiscard]] virtual QString pick_open_file(const QString& title, const QString& filter) = 0;
    /// 选择目录; 取消返回空
    [[nodiscard]] virtual QString pick_directory(const QString& title)                        = 0;
    /// 选择保存路径; 取消返回空
    [[nodiscard]] virtual QString pick_save_file(const QString& title, const QString& filter) = 0;

    /// 输入文本; 取消返回 nullopt
    [[nodiscard]] virtual std::optional<QString>
    ask_text(const QString& title, const QString& prompt, const QString& initial)          = 0;

    /// 询问未入库文件的添加策略; 取消返回 nullopt
    [[nodiscard]] virtual std::optional<AddFilePolicy> ask_add_policy(const QString& title,
                                                                      const QString& text) = 0;
};
