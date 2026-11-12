#pragma once

#include <QString>

class QAction;
class QHeaderView;
class QMenu;
class QModelIndex;
class QPoint;
class QWidget;

class IColumnEditable;

/**
 * @brief 媒体库 / 播放列表 / 搜索面板共用的上下文菜单工具。
 */
namespace view_menus
{

/**
 * @brief 索引处"当前位置"的文本:取其 DisplayRole。
 *
 * 组节点只在第 0 列有文本(且该列跨列显示), 因此在其他列右键时回退到第 0 列,
 * 保证复制到的始终是用户看到的标题。
 */
[[nodiscard]] QString context_text_at(const QModelIndex& index);

/// 向菜单追加"复制"项:把 index 处的文本写入系统剪切板
QAction* add_copy_action(QMenu* menu, const QModelIndex& index, QWidget* parent);

/// 表头编辑菜单(插入 / 重命名 / 删除列), 播放列表与媒体库共用
void exec_column_edit_menu(QWidget* parent, QHeaderView* header, IColumnEditable* model,
                           const QPoint& pos);

} // namespace view_menus
