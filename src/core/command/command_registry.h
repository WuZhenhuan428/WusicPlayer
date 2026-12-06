#pragma once

#include <QString>

#include <functional>

namespace wusic::commands
{

/// 处理器注册入口(抽象)。
///
/// 组件只依赖本接口, 具体实现位于 service 层 (CommandService), 因此 core 不会反向
/// 依赖 view/service。组件的职责仅限"为已声明的命令绑定一个 handler";
/// 持久化、冲突判定、排序与呈现面(QAction/QShortcut)都由实现方负责。
class CommandRegistry
{
public:
    using Handler                                                 = std::function<void()>;

    CommandRegistry()                                             = default;
    virtual ~CommandRegistry()                                    = default;
    CommandRegistry(const CommandRegistry&)                       = delete;
    CommandRegistry& operator=(const CommandRegistry&)            = delete;
    CommandRegistry(CommandRegistry&&)                            = delete;
    CommandRegistry& operator=(CommandRegistry&&)                 = delete;

    /// 为命令绑定处理器。id 未声明时由实现方记录并忽略(实现方负责校验)。
    virtual void bind_handler(const QString& id, Handler handler) = 0;
};

} // namespace wusic::commands
