#include "model/shortcuts_view_model/shortcuts_view_model.hpp"

#include "core/command/command_spec.h"

ShortcutsViewModel::ShortcutsViewModel(QObject* parent) : QAbstractTableModel(parent) {}

QString ShortcutsViewModel::group_name(wusic::commands::CommandGroup group)
{
    switch (group) {
    case wusic::commands::CommandGroup::Playback:
        return tr("Playback");
    case wusic::commands::CommandGroup::Playlist:
        return tr("Playlist");
    case wusic::commands::CommandGroup::Library:
        return tr("Library");
    case wusic::commands::CommandGroup::Lyrics:
        return tr("Lyrics");
    case wusic::commands::CommandGroup::Window:
        return tr("Window");
    case wusic::commands::CommandGroup::Help:
        return tr("Help");
    case wusic::commands::CommandGroup::Count:
        break;
    }
    return {};
}

namespace
{

bool same_row(const wusic::shortcuts::CommandItem& lhs, const wusic::shortcuts::CommandItem& rhs)
{
    return lhs.spec.id == rhs.spec.id && lhs.spec.display_name == rhs.spec.display_name &&
           lhs.spec.group == rhs.spec.group && lhs.key == rhs.key && lhs.enabled == rhs.enabled &&
           lhs.conflict == rhs.conflict && lhs.conflict_with == rhs.conflict_with;
}

} // namespace

void ShortcutsViewModel::set_items(const QVector<wusic::shortcuts::CommandItem>& items)
{
    // 行集合(数量与命令顺序)变化才重置; 否则逐行比较, 只刷变化的部分
    bool same_structure = items_.size() == items.size();
    for (int row = 0; same_structure && row < items.size(); ++row) {
        same_structure = items_.at(row).spec.id == items.at(row).spec.id;
    }
    if (!same_structure) {
        beginResetModel();
        items_ = items;
        endResetModel();
        return;
    }

    for (int row = 0; row < items.size(); ++row) {
        if (same_row(items_.at(row), items.at(row))) {
            continue;
        }
        items_[row] = items.at(row);
        emit dataChanged(index(row, 0), index(row, ColCount - 1),
                         {Qt::DisplayRole, Qt::EditRole, RoleCommandId, RoleConflict,
                          RoleConflictWith, RoleEnabled});
    }
}

const QVector<wusic::shortcuts::CommandItem>& ShortcutsViewModel::items() const
{
    return items_;
}

QModelIndex ShortcutsViewModel::index(int row, int column, const QModelIndex& parent) const
{
    if (!hasIndex(row, column, parent)) {
        return {};
    }
    if (row < 0 || row >= items_.size()) {
        return {};
    }
    return createIndex(row, column);
}

int ShortcutsViewModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(items_.size());
}

int ShortcutsViewModel::columnCount(const QModelIndex& parent) const
{
    // 固定列: 动作名, 键位, 作用域, 冲突状态
    if (parent.isValid()) {
        return 0;
    }
    return ColCount;
}

QVariant ShortcutsViewModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= items_.size()) {
        return {};
    }
    const wusic::shortcuts::CommandItem& item = items_.at(index.row());

    if (role == Qt::TextAlignmentRole) {
        return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
    }
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case ColActionName:
            return item.spec.display_name;
        case ColKeySequence:
            return item.key.toString();
        case ColGroup:
            return group_name(item.spec.group);
        case ColConflict:
            return item.conflict ? tr("Conflict") : QString();
        default:
            return {};
        }
    }

    if (role == RoleCommandId) {
        return item.spec.id;
    }
    if (role == RoleConflict) {
        return item.conflict;
    }
    if (role == RoleConflictWith) {
        return item.conflict_with;
    }
    if (role == RoleEnabled) {
        return item.enabled;
    }
    return {};
}

QVariant ShortcutsViewModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
    case ColActionName:
        return tr("Action");
    case ColKeySequence:
        return tr("Shortcuts");
    case ColGroup:
        return tr("Group");
    case ColConflict:
        return tr("Status");
    default:
        return {};
    }
}

Qt::ItemFlags ShortcutsViewModel::flags(const QModelIndex& index) const
{
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    // 只读: 改键必须走"双击 -> 按键捕获对话框", 避免与默认委托形成两条路径
    return Qt::ItemIsSelectable | Qt::ItemIsEnabled;
}
