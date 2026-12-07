#include "service/command/binding_store.h"

#include "core/logger/logger_manager.h"

#include <QJsonArray>

#include <algorithm>

namespace wusic::commands
{

namespace
{

Logger* log()
{
    static Logger* instance = LoggerManager::file_logger("command", {"console", "gui"});
    return instance;
}

} // namespace

void BindingStore::set_defaults(const QVector<CommandSpec>& specs)
{
    for (const CommandSpec& spec : specs) {
        defaults_.insert(spec.id, spec.default_key);
    }
}

bool BindingStore::contains(const QString& id) const
{
    return defaults_.contains(id);
}

QKeySequence BindingStore::binding(const QString& id) const
{
    const auto overridden = overrides_.constFind(id);
    if (overridden != overrides_.constEnd()) {
        return overridden.value();
    }
    return defaults_.value(id);
}

bool BindingStore::set_keys(const QHash<QString, QKeySequence>& keys)
{
    bool changed = false;
    for (auto it = keys.constBegin(); it != keys.constEnd(); ++it) {
        if (!contains(it.key()) || binding(it.key()) == it.value()) {
            continue;
        }
        if (it.value() == defaults_.value(it.key())) {
            overrides_.remove(it.key()); // 回到默认值: 不留覆盖项
        } else {
            overrides_.insert(it.key(), it.value());
        }
        changed = true;
    }
    return changed;
}

void BindingStore::load_from_json(const QJsonObject& json)
{
    // ConfigManager 传入的是配置根对象; 同时兼容"已展开的子对象"形式
    QJsonObject sub = json.value(config_sub_key()).toObject();
    if (sub.isEmpty()) {
        sub = json;
    }

    const QJsonArray arr = sub.value(QStringLiteral("bindings")).toArray();
    if (defaults_.isEmpty() && !arr.isEmpty()) {
        // 命令表还没建立就加载配置: 所有条目都会被当成"已移除命令"丢弃
        log()->warn("[COMMAND] bindings loaded before command table ({} ignored)", arr.size());
    }

    overrides_.clear();
    for (const auto& value : arr) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject item = value.toObject();
        const QString id       = item.value(QStringLiteral("action_id")).toString();
        if (id.isEmpty() || !contains(id)) {
            continue; // 已从代码中移除的命令: 直接丢弃(不做兼容层)
        }
        const QKeySequence key = QKeySequence::fromString(
            item.value(QStringLiteral("key")).toString(), QKeySequence::PortableText);
        if (key != defaults_.value(id)) {
            overrides_.insert(id, key);
        }
    }
}

QJsonObject BindingStore::save_to_json()
{
    // 按 id 排序输出: QHash 迭代序不稳定, 否则每次保存的 JSON 顺序都会变
    QStringList ids = overrides_.keys();
    std::ranges::sort(ids);

    QJsonArray arr;
    for (const QString& id : ids) {
        QJsonObject item;
        item[QStringLiteral("action_id")] = id;
        item[QStringLiteral("key")] = overrides_.value(id).toString(QKeySequence::PortableText);
        arr.append(item);
    }

    QJsonObject obj;
    obj[QStringLiteral("bindings")] = arr;
    return obj;
}

QString BindingStore::config_sub_key() const
{
    return QStringLiteral("shortcuts");
}

} // namespace wusic::commands
