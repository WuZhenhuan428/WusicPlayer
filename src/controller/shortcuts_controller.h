#pragma once

#include "core/command/command_spec.h"
#include "model/shortcuts_view_model/shortcuts_types.hpp"
#include "model/shortcuts_view_model/shortcuts_view_model.hpp"

#include <QHash>
#include <QJsonObject>
#include <QKeySequence>
#include <QObject>
#include <QPointer>
#include <QShortcut>
#include <QString>
#include <QWidget>

#include <memory>

namespace wusic::commands
{
class CommandService;
}

/// @brief 快捷键的 Qt 呈现层。
///
/// 命令表、键位与冲突都在 commands::CommandService; 本类只做三件事:
/// 1. 按当前键位安装/更新 QShortcut(常驻对象, 改键只 setKey);
/// 2. 把命令表 + 键位 + 冲突汇总成 ShortcutsViewModel 的快照;
/// 3. 面板编辑的草稿状态(仅暂存, 不持久化)。
///
/// 命令由各组件通过 ICommandContributor 自行声明, 本类**不提供注册接口**。
class ShortcutsController : public QObject
{
    Q_OBJECT
public:
    explicit ShortcutsController(wusic::commands::CommandService* service,
                                 QObject* parent = nullptr);
    ~ShortcutsController() override;

    ShortcutsController(const ShortcutsController&)            = delete;
    ShortcutsController& operator=(const ShortcutsController&) = delete;
    ShortcutsController(ShortcutsController&&)                 = delete;
    ShortcutsController& operator=(ShortcutsController&&)      = delete;

    /// 按服务里的当前键位重建全部 QShortcut 与模型快照(命令表变化后调用)
    void reload();

    // ---- 面板编辑(draft): 改动先进草稿, apply_draft() 才落到 CommandService ----
    /// 记录一条草稿; 不可编辑的命令被忽略, 与当前键相同的改动直接撤销(不算 pending)
    void set_draft_key(const QString& id, const QKeySequence& key);
    /// 把全部可编辑命令的草稿键位恢复为默认值(仅预览, 仍需 apply_draft 提交)
    void set_draft_defaults();
    void clear_draft();
    /// 提交草稿; 草稿内有键位冲突时拒绝并返回 false
    bool apply_draft();
    [[nodiscard]] bool has_draft() const;
    [[nodiscard]] bool draft_has_conflicts() const;

    [[nodiscard]] ShortcutsViewModel* view_model() const;
    [[nodiscard]] wusic::commands::CommandService* service() const;

signals:
    /// 草稿状态变化: pending = 有未提交改动, conflict = 草稿里存在键位冲突
    void sgn_draft_changed(bool pending, bool conflict);

private:
    void install_shortcut(const QString& id);
    void rebuild_view_model();
    [[nodiscard]] QKeySequence effective_key(const QString& id) const;
    /// 丢弃与已提交键位相同的草稿项(改回原值 = 没有改动)
    void drop_noop_drafts();

    wusic::commands::CommandService* service_;
    QHash<QString, QPointer<QShortcut>> runtime_map_;
    QHash<QString, QKeySequence> draft_;
    bool draft_conflict_            = false;
    ShortcutsViewModel* view_model_ = nullptr;
};
