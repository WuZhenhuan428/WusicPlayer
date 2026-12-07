#include "service/command/command_conflicts.h"

#include <QHash>

namespace wusic::commands
{

namespace
{

// 分隔符避免 "a|b" 与 "a"+"" 之类的歧义
constexpr QChar kGroupSeparator = QChar(0x1f);

QString group_key_of(const KeyEntry& entry)
{
    return entry.domain + kGroupSeparator + entry.key.toString(QKeySequence::PortableText);
}

bool participates(const KeyEntry& entry)
{
    return !entry.domain.isEmpty() && !entry.key.isEmpty();
}

} // namespace

QString conflict_domain(CommandScope scope, const QWidget* host)
{
    if (scope == CommandScope::Application) {
        return QStringLiteral("app");
    }
    if (host == nullptr) {
        return {};
    }
    return QStringLiteral("widget:") + QString::number(reinterpret_cast<quintptr>(host), 16);
}

QVector<CommandConflict> find_conflicts(const QVector<KeyEntry>& entries)
{
    QHash<QString, QVector<QString>> groups;
    groups.reserve(entries.size());
    for (const KeyEntry& entry : entries) {
        if (participates(entry)) {
            groups[group_key_of(entry)].push_back(entry.id);
        }
    }

    QVector<CommandConflict> conflicts;
    for (const KeyEntry& entry : entries) {
        if (!participates(entry)) {
            continue;
        }
        const QVector<QString> members = groups.value(group_key_of(entry));
        if (members.size() < 2) {
            continue;
        }
        for (const QString& member : members) {
            if (member != entry.id) {
                conflicts.push_back({entry.id, member});
                break;
            }
        }
    }
    return conflicts;
}

} // namespace wusic::commands
