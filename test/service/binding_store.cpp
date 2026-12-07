#include "service/command/binding_store.h"
#include "core/command/command_spec.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QString>

#include <catch2/catch_test_macros.hpp>

using namespace wusic::commands;

namespace
{

CommandSpec make_spec(const QString& id, const QKeySequence& key, CommandScope scope)
{
    CommandSpec spec;
    spec.id          = id;
    spec.group       = CommandGroup::Playback;
    spec.default_key = key;
    spec.scope       = scope;
    return spec;
}

QVector<CommandSpec> sample_specs()
{
    return {make_spec(QStringLiteral("playback.play_pause"), QKeySequence(Qt::Key_Space),
                      CommandScope::Application),
            make_spec(QStringLiteral("library.refresh"), QKeySequence(Qt::Key_F5),
                      CommandScope::Component)};
}

} // namespace

TEST_CASE("默认值来自 CommandSpec", "[command]")
{
    BindingStore store;
    store.set_defaults(sample_specs());

    CHECK(store.contains(QStringLiteral("playback.play_pause")));
    CHECK(store.binding(QStringLiteral("playback.play_pause")) == QKeySequence(Qt::Key_Space));

    // 未声明的命令不参与(无默认, 也不允许设键)
    CHECK_FALSE(store.contains(QStringLiteral("nope.nothing")));
    CHECK(store.binding(QStringLiteral("nope.nothing")).isEmpty());
    CHECK_FALSE(store.set_keys({{QStringLiteral("nope.nothing"), QKeySequence(Qt::Key_F1)}}));
}

TEST_CASE("覆盖值优先, 改回默认值则不留覆盖", "[command]")
{
    BindingStore store;
    store.set_defaults(sample_specs());

    REQUIRE(
        store.set_keys({{QStringLiteral("library.refresh"), QKeySequence(Qt::CTRL | Qt::Key_R)}}));
    CHECK(store.binding(QStringLiteral("library.refresh")) == QKeySequence(Qt::CTRL | Qt::Key_R));

    // 改回默认值: 不再算一次改动, 配置里也不该留覆盖项
    CHECK(store.set_keys({{QStringLiteral("library.refresh"), QKeySequence(Qt::Key_F5)}}));
    CHECK(store.save_to_json().value(QStringLiteral("bindings")).toArray().isEmpty());

    // 值没变: 返回 false, 调用方据此不重装快捷键
    CHECK_FALSE(store.set_keys({{QStringLiteral("library.refresh"), QKeySequence(Qt::Key_F5)}}));

    // 空键 = 解绑, 属于有效改动
    REQUIRE(store.set_keys({{QStringLiteral("library.refresh"), QKeySequence()}}));
    CHECK(store.binding(QStringLiteral("library.refresh")).isEmpty());
}

TEST_CASE("配置读写往返", "[command]")
{
    BindingStore store;
    store.set_defaults(sample_specs());
    REQUIRE(store.set_keys(
        {{QStringLiteral("playback.play_pause"), QKeySequence(Qt::CTRL | Qt::Key_Space)}}));

    const QJsonObject saved = store.save_to_json();

    BindingStore restored;
    restored.set_defaults(sample_specs());
    // ConfigManager 传入的是配置根对象: 包一层子键以覆盖真实路径
    QJsonObject root;
    root.insert(store.config_sub_key(), saved);
    restored.load_from_json(root);

    CHECK(restored.binding(QStringLiteral("playback.play_pause")) ==
          QKeySequence(Qt::CTRL | Qt::Key_Space));
    // 未写进配置的命令仍取默认值
    CHECK(restored.binding(QStringLiteral("library.refresh")) == QKeySequence(Qt::Key_F5));
    CHECK(restored.config_sub_key() == QStringLiteral("shortcuts"));
}

TEST_CASE("保存顺序与 QHash 迭代序无关", "[command]")
{
    BindingStore store;
    store.set_defaults(
        {make_spec(QStringLiteral("c.third"), QKeySequence(), CommandScope::Application),
         make_spec(QStringLiteral("a.first"), QKeySequence(), CommandScope::Application),
         make_spec(QStringLiteral("b.second"), QKeySequence(), CommandScope::Application)});
    store.set_keys({{QStringLiteral("c.third"), QKeySequence(Qt::Key_F3)},
                    {QStringLiteral("a.first"), QKeySequence(Qt::Key_F1)},
                    {QStringLiteral("b.second"), QKeySequence(Qt::Key_F2)}});

    const QJsonArray bindings = store.save_to_json().value(QStringLiteral("bindings")).toArray();
    REQUIRE(bindings.size() == 3);
    CHECK(bindings.at(0).toObject().value(QStringLiteral("action_id")).toString() ==
          QStringLiteral("a.first"));
    CHECK(bindings.at(1).toObject().value(QStringLiteral("action_id")).toString() ==
          QStringLiteral("b.second"));
    CHECK(bindings.at(2).toObject().value(QStringLiteral("action_id")).toString() ==
          QStringLiteral("c.third"));
}

TEST_CASE("配置里已移除的命令被丢弃", "[command]")
{
    BindingStore store;
    store.set_defaults(sample_specs());

    QJsonObject stale;
    stale[QStringLiteral("action_id")] = QStringLiteral("removed.command");
    stale[QStringLiteral("key")]       = QStringLiteral("Ctrl+Q");
    QJsonObject payload;
    payload[QStringLiteral("bindings")] = QJsonArray{stale};
    QJsonObject root;
    root.insert(store.config_sub_key(), payload);

    store.load_from_json(root);
    CHECK_FALSE(store.contains(QStringLiteral("removed.command")));
    // 未受影响的命令仍是默认值
    CHECK(store.binding(QStringLiteral("library.refresh")) == QKeySequence(Qt::Key_F5));
}
