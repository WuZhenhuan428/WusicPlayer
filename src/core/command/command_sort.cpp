#include "core/command/command_sort.h"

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

} // namespace wusic::commands
