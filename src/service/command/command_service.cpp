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
    // 先登记宿主再入表: 重复 id 会被 add_specs 丢弃, 不能让后来的组件劫持先声明者的宿主
    if (QWidget* host = contributor.command_host()) {
        for (const CommandSpec& spec : specs) {
            if (!specs_.contains(spec.id)) {
                hosts_.insert(spec.id, host);
            }
        }
    }
    add_specs(specs);
    contributor.bind_commands(*this);
}

void CommandService::add_specs(const QVector<CommandSpec>& specs)
{
    if (sealed_) {
        log()->warn("[COMMAND] add_specs after seal ignored ({} specs)", specs.size());
        return;
    }

    // 分散注册的核心风险就是"撞 id": 早发现早报错, 不允许后者静默覆盖前者
    QVector<CommandSpec> accepted;
    accepted.reserve(specs.size());
    for (const CommandSpec& spec : specs) {
        if (specs_.contains(spec.id)) {
            log()->error("[COMMAND] duplicate id ignored: {}", spec.id.toStdString());
            continue;
        }
        specs_.insert(spec.id, spec);
        accepted.push_back(spec);
    }
    bindings_.set_defaults(accepted);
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

    for (const CommandSpec& spec : sorted) {
        if (!handlers_.contains(spec.id)) {
            log()->warn("[COMMAND] no handler bound: {}", spec.id.toStdString());
        }
        if (spec.editable && spec.default_key.isEmpty()) {
            log()->warn("[COMMAND] editable command without default key: {}",
                        spec.id.toStdString());
        }
        if (spec.scope == CommandScope::Component && host(spec.id) == nullptr) {
            // 没有宿主就装不了 QShortcut; 面板却会显示"已绑定", 必须让人能看见
            log()->warn("[COMMAND] component command without host: {}", spec.id.toStdString());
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

QKeySequence CommandService::binding(const QString& id) const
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

void CommandService::set_keys(const QHash<QString, QKeySequence>& keys)
{
    QHash<QString, QKeySequence> accepted;
    accepted.reserve(keys.size());
    for (auto it = keys.constBegin(); it != keys.constEnd(); ++it) {
        const auto spec = specs_.constFind(it.key());
        if (spec == specs_.constEnd() || !spec->editable) {
            // 不可编辑的命令(如"锁定桌面歌词")只能由菜单/按钮触发, 不接受用户改键
            log()->warn("[COMMAND] key ignored for non-editable/unknown id: {}",
                        it.key().toStdString());
            continue;
        }
        accepted.insert(it.key(), it.value());
    }
    if (bindings_.set_keys(accepted)) {
        emit sgn_bindings_reloaded();
    }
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
