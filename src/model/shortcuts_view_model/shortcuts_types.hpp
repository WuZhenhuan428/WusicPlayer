#pragma once

#include "core/command/command_spec.h"

#include <QKeySequence>
#include <QString>

namespace wusic::shortcuts
{

/// 快捷键面板的一行: 命令声明 + 当前键位 + 冲突结果。
/// 由 ShortcutsController 汇总后交给 ShortcutsViewModel, 模型本身不做计算。
struct CommandItem
{
    commands::CommandSpec spec;
    QKeySequence key;
    bool enabled  = true;
    bool conflict = false;
    QString conflict_with; // 与哪个命令 id 冲突
};

} // namespace wusic::shortcuts
