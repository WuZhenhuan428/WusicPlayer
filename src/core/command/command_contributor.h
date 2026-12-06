#pragma once

#include "core/command/command_registry.h"
#include "core/command/command_spec.h"

#include <QVector>

class QWidget;

namespace wusic::commands
{

/// 组件实现本接口来声明"我能被触发哪些行为"。
///
/// 约定:
/// - 只在组合根(AppController)统一遍历调用一次, **不要**在组件构造函数里自行注册;
///   否则瞬态面板(WA_DeleteOnClose)会重复注册, 销毁后命令还会消失。
/// - handler 必须容忍目标控件可能已不存在(用 QPointer 判空)。
class ICommandContributor
{
public:
    ICommandContributor()                                            = default;
    virtual ~ICommandContributor()                                   = default;
    ICommandContributor(const ICommandContributor&)                  = delete;
    ICommandContributor& operator=(const ICommandContributor&)       = delete;
    ICommandContributor(ICommandContributor&&)                       = delete;
    ICommandContributor& operator=(ICommandContributor&&)            = delete;

    /// 声明的命令(纯数据, 不含 handler)
    [[nodiscard]] virtual QVector<CommandSpec> command_specs() const = 0;
    /// 为上面声明的命令绑定处理器; 由组合根调用一次
    virtual void bind_commands(CommandRegistry& registry)            = 0;
    /// 宿主控件: `CommandScope::Component` 的快捷键挂在这里; nullptr 表示全局
    [[nodiscard]] virtual QWidget* command_host() const
    {
        return nullptr;
    }
};

} // namespace wusic::commands
