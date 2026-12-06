#include "core/command/command_sort.h"

#include <QSet>
#include <algorithm>

namespace wusic::commands
{

bool display_less(const CommandSpec& lhs, const CommandSpec& rhs)
{
    const int lhs_group = static_cast<int>(lhs.group);
    const int rhs_group = static_cast<int>(rhs.group);
    if (lhs_group != rhs_group) {
        return lhs_group < rhs_group;
    }
    if (lhs.order != rhs.order) {
        return lhs.order < rhs.order;
    }
    return lhs.id < rhs.id;
}

QVector<CommandSpec> sorted_for_display(QVector<CommandSpec> specs)
{
    std::ranges::sort(specs, display_less);
    return specs;
}

QVector<QString> duplicate_ids(const QVector<CommandSpec>& specs)
{
    QSet<QString> seen;
    QVector<QString> duplicated;
    for (const CommandSpec& spec : specs) {
        if (seen.contains(spec.id)) {
            if (!duplicated.contains(spec.id)) {
                duplicated.push_back(spec.id);
            }
            continue;
        }
        seen.insert(spec.id);
    }
    return duplicated;
}

} // namespace wusic::commands
