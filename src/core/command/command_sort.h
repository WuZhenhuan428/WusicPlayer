#pragma once

#include "core/command/command_spec.h"

#include <QString>
#include <QVector>

namespace wusic::commands
{

/// 展示顺序: (group, order, id)。
/// id 作为最终兜底, 因此两个组件误用相同 order 时顺序依然确定。
[[nodiscard]] bool display_less(const CommandSpec& lhs, const CommandSpec& rhs);

/// 返回按展示顺序排好的副本(不改入参)。与注册顺序、容器迭代序无关。
[[nodiscard]] QVector<CommandSpec> sorted_for_display(QVector<CommandSpec> specs);

} // namespace wusic::commands
