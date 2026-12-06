#pragma once

#include "core/command/command_spec.h"
#include "core/config_manager/i_configurable.h"

#include <QHash>
#include <QJsonObject>
#include <QKeySequence>
#include <QString>
#include <QVector>

namespace wusic::commands
{

/// 一条命令的当前键位
struct CommandBinding
{
    QKeySequence key;
    bool enabled = true;
};

/**
 * @brief 用户键位存储: 默认值来自 CommandSpec, 覆盖值来自配置文件。
 *
 * 只做数据与持久化, 不关心呈现面。键位冲突判定见 command_conflicts.h (纯函数)。
 * 配置格式:
 *   "shortcuts": { "bindings": [ { "action_id": ..., "key": ..., "enabled": ... } ] }
 * 与迁移前的 ShortcutsController 一致, 因此旧配置可直接读取。
 */
class BindingStore : public IConfigurable
{
public:
    /// 记录命令的默认键位(重复调用以最后一次为准)
    void set_defaults(const QVector<CommandSpec>& specs);

    [[nodiscard]] bool contains(const QString& id) const;
    /// 缺省返回空键/启用; 已声明但无覆盖时返回默认值
    [[nodiscard]] CommandBinding binding(const QString& id) const;

    bool set_key(const QString& id, const QKeySequence& key);
    bool set_enabled(const QString& id, bool enabled);
    void reset_to_defaults();

    // ---- IConfigurable ----
    void load_from_json(const QJsonObject& json) override;
    QJsonObject save_to_json() override;
    [[nodiscard]] QString config_sub_key() const override;

private:
    QHash<QString, CommandBinding> defaults_;
    QHash<QString, CommandBinding> overrides_;
};

} // namespace wusic::commands
