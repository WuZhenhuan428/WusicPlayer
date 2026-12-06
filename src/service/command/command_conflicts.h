#pragma once

#include <QKeySequence>
#include <QString>
#include <QVector>

namespace wusic::commands
{

/// 参与冲突判定的一个键位
struct KeyEntry
{
    QString id;
    /// 冲突域: 同一域内的命令"可能同时可触发", 才需要判重。
    /// 由调用方决定粒度(现状按 Application/Component, 将来可按组件 id)。
    QString domain;
    QKeySequence key;
    bool enabled = true;
};

struct CommandConflict
{
    QString id;
    /// 与谁冲突(同一域内最先出现的另一个命令)
    QString conflicts_with;
};

/// 同一域内出现相同非空键位即视为冲突; 每个参与者都会得到一条结果。
/// 空键与禁用的命令不参与。结果按输入顺序输出, 便于稳定展示。
[[nodiscard]] QVector<CommandConflict> find_conflicts(const QVector<KeyEntry>& entries);

} // namespace wusic::commands
