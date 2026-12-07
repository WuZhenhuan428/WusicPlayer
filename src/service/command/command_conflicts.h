#pragma once

#include "core/command/command_spec.h"

#include <QKeySequence>
#include <QString>
#include <QVector>

class QWidget;

namespace wusic::commands
{

/// 参与冲突判定的一个键位
struct KeyEntry
{
    QString id;
    /// 冲突域: 同一域内的命令"可能同时可触发", 才需要判重。空串表示不参与判定。
    /// 由 conflict_domain() 生成, 不要手工拼。
    QString domain;
    QKeySequence key;
};

struct CommandConflict
{
    QString id;
    /// 与谁冲突(同一域内最先出现的另一个命令)
    QString conflicts_with;
};

/// 冲突域: 只有"可能同时可触发"的命令才共享一个域。
///
/// - Application: 全局生效, 一切 Application 命令共用一个域;
/// - Component: 只在自己的宿主控件内生效, 因此**每个宿主一个域** —— 不同组件的
///   相同键并不冲突(例如播放列表树与搜索面板各自的 Up/Down)。
/// - Component 但没有宿主(无法触发): 返回空串, 不参与判定。
[[nodiscard]] QString conflict_domain(CommandScope scope, const QWidget* host);

/// 同一域内出现相同非空键位即视为冲突; 每个参与者都会得到一条结果。
/// 空键不参与。结果按输入顺序输出, 便于稳定展示。
[[nodiscard]] QVector<CommandConflict> find_conflicts(const QVector<KeyEntry>& entries);

} // namespace wusic::commands
