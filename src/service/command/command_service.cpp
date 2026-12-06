#include "service/command/command_service.h"

#include "core/command/command_sort.h"
#include "core/logger/logger_manager.h"

#include <QWidget>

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

CommandService::CommandService(QObject* parent) : QObject(parent) {}

void CommandService::add_contributor(ICommandContributor& contributor)
{
    const QVector<CommandSpec> specs = contributor.command_specs();
    add_specs(specs);
    if (QWidget* host = contributor.command_host()) {
        for (const CommandSpec& spec : specs) {
            hosts_.insert(spec.id, host);
        }
    }
    contributor.bind_commands(*this);
}

void CommandService::add_specs(const QVector<CommandSpec>& specs)
{
    if (sealed_) {
        log()->warn("[COMMAND] add_specs after seal ignored ({} specs)", specs.size());
        return;
    }
    for (const CommandSpec& spec : specs) {
        specs_.insert(spec.id, spec);
    }
    bindings_.set_defaults(specs);
}

void CommandService::bind_handler(const QString& id, Handler handler)
{
    if (sealed_) {
        log()->warn("[COMMAND] bind_handler after seal ignored: {}", id.toStdString());
        return;
    }
    handlers_.insert(id, std::move(handler));
}

void CommandService::seal()
{
    if (sealed_) {
        return;
    }
    sealed_                           = true;

    const QVector<CommandSpec> sorted = sorted_for_display(specs_.values());

    // 重复 id 在 QHash 阶段已被合并, 这里用原始列表无法发现; 改为校验处理器与默认键
    for (const CommandSpec& spec : sorted) {
        if (!handlers_.contains(spec.id)) {
            log()->warn("[COMMAND] no handler bound: {}", spec.id.toStdString());
        }
        if (spec.editable && spec.default_key.isEmpty()) {
            log()->warn("[COMMAND] editable command without default key: {}",
                        spec.id.toStdString());
        }
    }
    log()->info("[COMMAND] sealed with {} commands", sorted.size());
}

bool CommandService::contains(const QString& id) const
{
    return specs_.contains(id);
}

QVector<CommandSpec> CommandService::specs() const
{
    return sorted_for_display(specs_.values());
}

CommandSpec CommandService::spec(const QString& id) const
{
    return specs_.value(id, CommandSpec{});
}

CommandBinding CommandService::binding(const QString& id) const
{
    return bindings_.binding(id);
}

QWidget* CommandService::host(const QString& id) const
{
    return hosts_.value(id).data();
}

void CommandService::set_default_host(QWidget* host)
{
    default_host_ = host;
}

QWidget* CommandService::default_host() const
{
    return default_host_.data();
}

bool CommandService::set_key(const QString& id, const QKeySequence& key)
{
    if (!bindings_.set_key(id, key)) {
        return false;
    }
    emit sgn_binding_changed(id, key);
    return true;
}

void CommandService::set_keys(const QHash<QString, QKeySequence>& keys)
{
    bool changed = false;
    for (auto it = keys.constBegin(); it != keys.constEnd(); ++it) {
        if (bindings_.set_key(it.key(), it.value())) {
            changed = true;
        }
    }
    if (changed) {
        emit sgn_bindings_reloaded();
    }
}

void CommandService::set_enabled(const QString& id, bool enabled)
{
    if (bindings_.set_enabled(id, enabled)) {
        emit sgn_binding_changed(id, bindings_.binding(id).key);
    }
}

void CommandService::reset_to_defaults()
{
    bindings_.reset_to_defaults();
    emit sgn_bindings_reloaded();
}

QVector<CommandConflict> CommandService::conflicts() const
{
    // 冲突域按作用域区分: 全局命令与组件命令不会"同时可触发", 互不判重
    QVector<KeyEntry> entries;
    entries.reserve(specs_.size());
    for (const CommandSpec& spec : specs()) {
        const CommandBinding current = bindings_.binding(spec.id);
        entries.push_back({spec.id,
                           spec.scope == CommandScope::Application ? QStringLiteral("Application")
                                                                   : QStringLiteral("Component"),
                           current.key, current.enabled});
    }
    return find_conflicts(entries);
}

void CommandService::invoke(const QString& id)
{
    const Handler handler = handlers_.value(id);
    if (!handler) {
        log()->warn("[COMMAND] invoke without handler: {}", id.toStdString());
        return;
    }
    handler();
}

void CommandService::load_from_json(const QJsonObject& json)
{
    bindings_.load_from_json(json);
    emit sgn_bindings_reloaded();
}

QJsonObject CommandService::save_to_json()
{
    return bindings_.save_to_json();
}

QString CommandService::config_sub_key() const
{
    return bindings_.config_sub_key();
}

} // namespace wusic::commands
