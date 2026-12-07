#pragma once

#include "core/command/command_contributor.h"
#include "core/command/command_registry.h"
#include "core/command/command_spec.h"
#include "core/config_manager/i_configurable.h"
#include "service/command/binding_store.h"
#include "service/command/command_conflicts.h"

#include <QHash>
#include <QJsonObject>
#include <QKeySequence>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

class QWidget;

namespace wusic::commands
{

/**
 * @brief 命令中心: 收集组件声明的命令 + 处理器, 持有一份 BindingStore。
 *
 * 职责边界:
 * - 知道"有哪些命令 / 键位是什么 / 触发哪一个"
 * - **不**创建 QAction / QShortcut, 呈现面由调用方(ShortcutsController、菜单、托盘)安装
 * - 持久化通过本类的 IConfigurable 转发给 BindingStore (单一配置文件入口)
 *
 * 生命周期约定: 组合根遍历所有 ICommandContributor 收集命令, 之后调用 seal() 校验;
 * seal() 之后不再接受新的声明(避免运行期悄悄改变命令表)。
 */
class CommandService : public QObject, public CommandRegistry, public IConfigurable
{
    Q_OBJECT
public:
    explicit CommandService(QObject* parent = nullptr);

    /// 收集一个组件的声明与处理器(seal 之前有效)
    void add_contributor(ICommandContributor& contributor);
    void add_specs(const QVector<CommandSpec>& specs);

    // ---- CommandRegistry ----
    void bind_handler(const QString& id, Handler handler) override;

    /// 校验并固定命令表: 重复 id / 未绑定处理器 / 可编辑却无默认键 / 组件命令缺宿主
    void seal();
    [[nodiscard]] bool sealed() const
    {
        return sealed_;
    }

    [[nodiscard]] bool contains(const QString& id) const;
    /// 已按展示顺序排序
    [[nodiscard]] QVector<CommandSpec> specs() const;
    [[nodiscard]] CommandSpec spec(const QString& id) const;
    /// 当前键位; 空键表示没有快捷键
    [[nodiscard]] QKeySequence binding(const QString& id) const;
    /// 命令的宿主控件(Component 作用域); nullptr 表示已声明但未提供
    [[nodiscard]] QWidget* host(const QString& id) const;
    /// 全局命令的落点(通常为主窗口), 由组合根注入
    void set_default_host(QWidget* host);
    [[nodiscard]] QWidget* default_host() const;

    /// 批量改键(面板 Apply): 忽略不可编辑/未声明的 id, 全部写入后只发一次 sgn_bindings_reloaded
    void set_keys(const QHash<QString, QKeySequence>& keys);

    /// 触发命令。**不**检查键位是否为空: 键位只决定"怎么触发", 不决定"能不能触发"
    /// (菜单项、按钮也走这里), 这与"禁用一个快捷键 ≠ 禁用该功能"一致。
    void invoke(const QString& id);

    [[nodiscard]] BindingStore& bindings()
    {
        return bindings_;
    }

    // ---- IConfigurable (转发给 BindingStore) ----
    void load_from_json(const QJsonObject& json) override;
    QJsonObject save_to_json() override;
    [[nodiscard]] QString config_sub_key() const override;

signals:
    /// 键位整体变化(配置加载 / 面板 Apply)之后发出, 呈现面据此全量重装
    void sgn_bindings_reloaded();

private:
    QHash<QString, CommandSpec> specs_;
    QHash<QString, Handler> handlers_;
    QHash<QString, QPointer<QWidget>> hosts_;
    QPointer<QWidget> default_host_;
    BindingStore bindings_;
    bool sealed_ = false;
};

} // namespace wusic::commands
