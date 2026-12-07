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

/**
 * @brief 键位存储: 默认值来自 CommandSpec, 覆盖值来自配置文件。
 *
 * 空键即"没有快捷键"(用户清空即解绑), 因此不单独维护 enabled 标志。
 * 覆盖值等于默认值时不写覆盖, 配置里只留真正的自定义项。
 * 配置格式: "shortcuts": { "bindings": [ { "action_id": ..., "key": ... } ] }
 */
class BindingStore : public IConfigurable
{
public:
    /// 记录命令的默认键位(重复调用以最后一次为准)
    void set_defaults(const QVector<CommandSpec>& specs);

    [[nodiscard]] bool contains(const QString& id) const;
    /// 缺省(或用户清空)返回空键
    [[nodiscard]] QKeySequence binding(const QString& id) const;

    /// 批量写入; 未声明的 id 被忽略。返回是否发生了实际变化
    bool set_keys(const QHash<QString, QKeySequence>& keys);

    // ---- IConfigurable ----
    void load_from_json(const QJsonObject& json) override;
    QJsonObject save_to_json() override;
    [[nodiscard]] QString config_sub_key() const override;

private:
    QHash<QString, QKeySequence> defaults_;
    QHash<QString, QKeySequence> overrides_;
};

} // namespace wusic::commands
