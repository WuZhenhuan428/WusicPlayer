#pragma once

#include "model/shortcuts_view_model/shortcuts_types.hpp"

#include <QAbstractTableModel>
#include <QModelIndex>
#include <QString>
#include <QVector>

/**
 * @brief 快捷键面板的只读快照模型。
 *
 * 数据(命令表 / 键位 / 冲突)由 ShortcutsController 从 CommandService 汇总后一次写入,
 * 模型本身不做冲突计算、不接受编辑写入 —— 唯一改键入口是"双击 -> 按键捕获对话框"。
 */
class ShortcutsViewModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column // NOLINT(cppcoreguidelines-use-enum-class)
    {
        ColActionName = 0,
        ColKeySequence,
        ColGroup,
        ColConflict,
        ColCount,
    };

    enum UserRole // NOLINT(cppcoreguidelines-use-enum-class)
    {
        RoleCommandId = Qt::UserRole + 1,
        RoleConflict,
        RoleConflictWith,
        RoleEnabled,
    };

    explicit ShortcutsViewModel(QObject* parent = nullptr);

    /// 写入快照(行序由调用方决定, 已按 (group, order, id) 排好)。
    /// 行集合不变时只对变化的行发 dataChanged, 避免丢失选中行与滚动位置。
    void set_items(const QVector<wusic::shortcuts::CommandItem>& items);
    [[nodiscard]] const QVector<wusic::shortcuts::CommandItem>& items() const;

    [[nodiscard]] QModelIndex index(int row, int column,
                                    const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index,
                                int role = Qt::DisplayRole) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                      int role) const override;
    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& index) const override;

private:
    [[nodiscard]] static QString group_name(wusic::commands::CommandGroup group);

    QVector<wusic::shortcuts::CommandItem> items_;
};
