#include "service/command/command_service.h"
#include "core/command/command_contributor.h"
#include "core/command/command_registry.h"
#include "core/command/command_spec.h"

#include <QJsonObject>
#include <QKeySequence>
#include <QString>
#include <QVector>

#include <catch2/catch_test_macros.hpp>

using namespace wusic::commands;

namespace
{

CommandSpec make_spec(const QString& id, int order, const QKeySequence& key,
                      CommandScope scope = CommandScope::Application)
{
    CommandSpec spec;
    spec.id          = id;
    spec.group       = CommandGroup::Playback;
    spec.order       = order;
    spec.default_key = key;
    spec.scope       = scope;
    return spec;
}

/// 模拟一个组件: 声明两条命令, 记录被触发的 id
class FakeComponent : public ICommandContributor
{
public:
    explicit FakeComponent(QStringList* invoked) : invoked_(invoked) {}

    [[nodiscard]] QVector<CommandSpec> command_specs() const override
    {
        return {make_spec(QStringLiteral("fake.first"), 10, QKeySequence(Qt::Key_F1)),
                make_spec(QStringLiteral("fake.second"), 20, QKeySequence(Qt::Key_F2))};
    }

    void bind_commands(CommandRegistry& registry) override
    {
        registry.bind_handler(QStringLiteral("fake.first"),
                              [this]() { invoked_->push_back(QStringLiteral("fake.first")); });
        registry.bind_handler(QStringLiteral("fake.second"),
                              [this]() { invoked_->push_back(QStringLiteral("fake.second")); });
    }

private:
    QStringList* invoked_;
};

} // namespace

TEST_CASE("收集组件声明的命令并分发触发", "[command]")
{
    QStringList invoked;
    FakeComponent component(&invoked);
    CommandService service;

    service.add_contributor(component);

    CHECK(service.contains(QStringLiteral("fake.first")));
    CHECK(service.contains(QStringLiteral("fake.second")));
    // 行序由 (group, order, id) 决定
    const QVector<CommandSpec> specs = service.specs();
    REQUIRE(specs.size() == 2);
    CHECK(specs.at(0).id == QStringLiteral("fake.first"));

    service.invoke(QStringLiteral("fake.second"));
    REQUIRE(invoked.size() == 1);
    CHECK(invoked.at(0) == QStringLiteral("fake.second"));

    // 未声明的 id: 不崩溃, 不产生调用
    service.invoke(QStringLiteral("nope.nothing"));
    CHECK(invoked.size() == 1);
}

TEST_CASE("seal 之后拒绝新增声明与处理器", "[command]")
{
    CommandService service;
    service.add_specs({make_spec(QStringLiteral("a.one"), 10, QKeySequence(Qt::Key_F1))});
    service.bind_handler(QStringLiteral("a.one"), []() {});

    service.seal();
    CHECK(service.sealed());

    service.add_specs({make_spec(QStringLiteral("a.late"), 20, QKeySequence(Qt::Key_F2))});
    CHECK_FALSE(service.contains(QStringLiteral("a.late")));
}

TEST_CASE("批量改键生效, 未声明 id 被忽略", "[command]")
{
    CommandService service;
    service.add_specs({make_spec(QStringLiteral("a.one"), 10, QKeySequence(Qt::Key_F1))});
    service.bind_handler(QStringLiteral("a.one"), []() {});

    service.set_keys({{QStringLiteral("a.one"), QKeySequence(Qt::CTRL | Qt::Key_F1)}});
    CHECK(service.binding(QStringLiteral("a.one")) == QKeySequence(Qt::CTRL | Qt::Key_F1));

    int reloads = 0;
    QObject::connect(&service, &CommandService::sgn_bindings_reloaded, [&reloads]() { ++reloads; });
    service.set_keys({{QStringLiteral("nope.nothing"), QKeySequence(Qt::Key_F2)}});
    CHECK(reloads == 0);
    CHECK(service.binding(QStringLiteral("a.one")) == QKeySequence(Qt::CTRL | Qt::Key_F1));
}

TEST_CASE("不可编辑的命令拒绝改键", "[command]")
{
    CommandSpec fixed = make_spec(QStringLiteral("lyrics.toggle_lock"), 20, QKeySequence());
    fixed.editable    = false;

    CommandService service;
    service.add_specs(
        {make_spec(QStringLiteral("a.editable"), 10, QKeySequence(Qt::Key_F1)), fixed});
    service.bind_handler(QStringLiteral("a.editable"), []() {});
    service.bind_handler(QStringLiteral("lyrics.toggle_lock"), []() {});

    service.set_keys({{QStringLiteral("lyrics.toggle_lock"), QKeySequence(Qt::CTRL | Qt::Key_L)},
                      {QStringLiteral("a.editable"), QKeySequence(Qt::CTRL | Qt::Key_F1)}});

    // 不可编辑 -> 键位保持为空; 可编辑项照常写入
    CHECK(service.binding(QStringLiteral("lyrics.toggle_lock")).isEmpty());
    CHECK(service.binding(QStringLiteral("a.editable")) == QKeySequence(Qt::CTRL | Qt::Key_F1));
}

TEST_CASE("重复 id 被拒绝, 后者不覆盖先声明的定义", "[command]")
{
    CommandService service;
    service.add_specs({make_spec(QStringLiteral("a.one"), 10, QKeySequence(Qt::Key_F1))});
    service.add_specs({make_spec(QStringLiteral("a.one"), 99, QKeySequence(Qt::Key_F2))});

    CHECK(service.specs().size() == 1);
    CHECK(service.spec(QStringLiteral("a.one")).order == 10);
    CHECK(service.binding(QStringLiteral("a.one")) == QKeySequence(Qt::Key_F1));
}

TEST_CASE("配置读写委托给 BindingStore", "[command]")
{
    CommandService service;
    service.add_specs({make_spec(QStringLiteral("a.one"), 10, QKeySequence(Qt::Key_F1))});
    service.bind_handler(QStringLiteral("a.one"), []() {});
    service.set_keys({{QStringLiteral("a.one"), QKeySequence(Qt::CTRL | Qt::Key_F1)}});

    const QJsonObject saved = service.save_to_json();
    CHECK(service.config_sub_key() == QStringLiteral("shortcuts"));

    CommandService restored;
    restored.add_specs({make_spec(QStringLiteral("a.one"), 10, QKeySequence(Qt::Key_F1))});
    QJsonObject root;
    root.insert(restored.config_sub_key(), saved);
    restored.load_from_json(root);
    CHECK(restored.binding(QStringLiteral("a.one")) == QKeySequence(Qt::CTRL | Qt::Key_F1));
}

TEST_CASE("未提供宿主的组件命令 host 为空", "[command]")
{
    QStringList invoked;
    FakeComponent component(&invoked);

    CommandService service;
    service.add_contributor(component);

    // 全局命令由组合根注入的默认宿主承载; 组件未声明宿主时这里为空
    CHECK(service.host(QStringLiteral("fake.first")) == nullptr);
    CHECK(service.default_host() == nullptr);
    service.set_default_host(nullptr);
    CHECK(service.default_host() == nullptr);
}

TEST_CASE("批量改键只发一次重载信号", "[command]")
{
    CommandService service;
    service.add_specs({make_spec(QStringLiteral("a.one"), 10, QKeySequence(Qt::Key_F1)),
                       make_spec(QStringLiteral("a.two"), 20, QKeySequence(Qt::Key_F2))});
    service.bind_handler(QStringLiteral("a.one"), []() {});
    service.bind_handler(QStringLiteral("a.two"), []() {});

    int reloads = 0;
    QObject::connect(&service, &CommandService::sgn_bindings_reloaded, [&reloads]() { ++reloads; });

    service.set_keys({{QStringLiteral("a.one"), QKeySequence(Qt::CTRL | Qt::Key_F1)},
                      {QStringLiteral("a.two"), QKeySequence(Qt::CTRL | Qt::Key_F2)}});

    CHECK(reloads == 1); // 批量提交只重装一次
    CHECK(service.binding(QStringLiteral("a.one")) == QKeySequence(Qt::CTRL | Qt::Key_F1));
    CHECK(service.binding(QStringLiteral("a.two")) == QKeySequence(Qt::CTRL | Qt::Key_F2));

    // 未声明的 id 被忽略, 不产生信号
    service.set_keys({{QStringLiteral("nope.nothing"), QKeySequence(Qt::Key_F3)}});
    CHECK(reloads == 1);
}
