#include "controller/shortcuts_controller.h"

#include "core/command/command_sort.h"
#include "core/logger/logger_manager.h"
#include "service/command/command_conflicts.h"
#include "service/command/command_service.h"

#include <algorithm>

namespace
{

Logger* log()
{
    static Logger* instance = LoggerManager::file_logger("command", {"console", "gui"});
    return instance;
}

} // namespace

ShortcutsController::ShortcutsController(wusic::commands::CommandService* service,
                                         QObject* parent) :
    QObject(parent), service_(service), view_model_(new ShortcutsViewModel(this))
{
    // 键位变化(用户 Apply / 配置加载)后统一重装与刷新
    connect(service_, &wusic::commands::CommandService::sgn_bindings_reloaded, this,
            &ShortcutsController::reload);
}

ShortcutsController::~ShortcutsController() = default;

void ShortcutsController::reload()
{
    const QVector<wusic::commands::CommandSpec> specs = service_->specs();
    for (const wusic::commands::CommandSpec& spec : specs) {
        install_shortcut(spec.id);
    }
    rebuild_view_model();
}

void ShortcutsController::install_shortcut(const QString& id)
{
    const wusic::commands::CommandSpec spec = service_->spec(id);
    const QKeySequence key                  = service_->binding(id);

    QShortcut* shortcut                     = runtime_map_.value(id);
    // 先禁用再改键: 同一键同时存在两个 QShortcut 会触发 ambiguous shortcut
    if (shortcut != nullptr) {
        shortcut->setEnabled(false);
    }

    // 全局命令挂在默认宿主(主窗口)上, 组件命令挂在组件自己身上
    QWidget* host = service_->host(id);
    if (host == nullptr && spec.scope == wusic::commands::CommandScope::Application) {
        host = service_->default_host();
    }
    if (key.isEmpty()) {
        return; // 用户清空了键位 = 没有快捷键(不是错误)
    }
    if (host == nullptr) {
        // 面板会显示这条命令"有键", 但实际装不上; seal() 已对 Component 情况告警, 这里补上运行期
        log()->warn("[COMMAND] no host for shortcut, skipped: {}", id.toStdString());
        return;
    }

    if (shortcut != nullptr && shortcut->parent() != host) {
        shortcut->deleteLater();
        runtime_map_.remove(id);
        shortcut = nullptr;
    }
    if (shortcut == nullptr) {
        shortcut = new QShortcut(host);
        connect(shortcut, &QShortcut::activated, this, [this, id]() { service_->invoke(id); });
        runtime_map_.insert(id, shortcut);
    }
    shortcut->setKey(key);
    shortcut->setContext(spec.scope == wusic::commands::CommandScope::Application
                             ? Qt::ApplicationShortcut
                             : Qt::WidgetWithChildrenShortcut);
    shortcut->setEnabled(true);
}

QKeySequence ShortcutsController::effective_key(const QString& id) const
{
    const auto draft = draft_.constFind(id);
    if (draft != draft_.constEnd()) {
        return draft.value();
    }
    return service_->binding(id);
}

void ShortcutsController::set_draft_key(const QString& id, const QKeySequence& key)
{
    if (!service_->contains(id)) {
        return;
    }
    if (!service_->spec(id).editable) {
        log()->warn("[COMMAND] reject rebind for non-editable command: {}", id.toStdString());
        return;
    }
    if (service_->binding(id) == key) {
        draft_.remove(id); // 改回原值: 视为没有改动
    } else {
        draft_.insert(id, key);
    }
    rebuild_view_model();
}

void ShortcutsController::set_draft_defaults()
{
    draft_.clear();
    for (const wusic::commands::CommandSpec& spec : service_->specs()) {
        if (spec.editable) {
            draft_.insert(spec.id, spec.default_key);
        }
    }
    drop_noop_drafts();
    rebuild_view_model();
}

void ShortcutsController::clear_draft()
{
    if (draft_.isEmpty()) {
        return;
    }
    draft_.clear();
    rebuild_view_model();
}

bool ShortcutsController::apply_draft()
{
    if (draft_.isEmpty()) {
        return false;
    }
    if (draft_conflict_) {
        // UI 已禁用 Apply; 这里再挡一次, 避免将来别的入口把冲突键写进去
        log()->warn("[COMMAND] apply rejected: draft has key conflicts");
        return false;
    }
    // 先清草稿: set_keys 会同步发 sgn_bindings_reloaded -> reload() 重建模型,
    // 此时渲染的就是提交后的状态, 不需要再自己刷一遍
    const QHash<QString, QKeySequence> pending = draft_;
    draft_.clear();
    service_->set_keys(pending);
    return true;
}

bool ShortcutsController::has_draft() const
{
    return !draft_.isEmpty();
}

bool ShortcutsController::draft_has_conflicts() const
{
    return draft_conflict_;
}

ShortcutsViewModel* ShortcutsController::view_model() const
{
    return view_model_;
}

wusic::commands::CommandService* ShortcutsController::service() const
{
    return service_;
}

void ShortcutsController::drop_noop_drafts()
{
    for (auto it = draft_.begin(); it != draft_.end();) {
        if (service_->binding(it.key()) == it.value()) {
            it = draft_.erase(it);
        } else {
            ++it;
        }
    }
}

void ShortcutsController::rebuild_view_model()
{
    const QVector<wusic::commands::CommandSpec> specs = service_->specs();

    QVector<wusic::commands::KeyEntry> entries;
    QVector<wusic::shortcuts::CommandItem> items;
    entries.reserve(specs.size());
    items.reserve(specs.size());

    for (const wusic::commands::CommandSpec& spec : specs) {
        const QKeySequence key = effective_key(spec.id);

        wusic::shortcuts::CommandItem item;
        item.spec = spec;
        item.key  = key;
        items.push_back(item);

        const QString domain =
            wusic::commands::conflict_domain(spec.scope, service_->host(spec.id));
        entries.push_back({spec.id, domain, key});
    }

    const QVector<wusic::commands::CommandConflict> conflicts =
        wusic::commands::find_conflicts(entries);
    // 只有"草稿改动涉及的"冲突才阻止提交: 已提交状态里的历史冲突(手改配置造成)
    // 必须允许用户改一处再 Apply, 否则 Apply 会被永久置灰、无从修复
    draft_conflict_ = std::ranges::any_of(
        conflicts, [this](const auto& conflict) { return draft_.contains(conflict.id); });
    for (const wusic::commands::CommandConflict& conflict : conflicts) {
        for (wusic::shortcuts::CommandItem& item : items) {
            if (item.spec.id != conflict.id) {
                continue;
            }
            item.conflict      = true;
            item.conflict_with = conflict.conflicts_with;
        }
    }

    view_model_->set_items(items);
    emit sgn_draft_changed(!draft_.isEmpty(), draft_conflict_);
}
