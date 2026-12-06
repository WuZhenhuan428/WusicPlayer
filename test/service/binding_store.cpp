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
    CHECK(store.binding(QStringLiteral("playback.play_pause")).key == QKeySequence(Qt::Key_Space));
    CHECK(store.binding(QStringLiteral("playback.play_pause")).enabled);

    // 未声明的命令不参与(无默认, 也不允许设键)
    CHECK_FALSE(store.contains(QStringLiteral("nope.nothing")));
    CHECK_FALSE(store.set_key(QStringLiteral("nope.nothing"), QKeySequence(Qt::Key_F1)));
}

TEST_CASE("覆盖值优先于默认值", "[command]")
{
    BindingStore store;
    store.set_defaults(sample_specs());

    REQUIRE(store.set_key(QStringLiteral("library.refresh"), QKeySequence(Qt::CTRL | Qt::Key_R)));
    CHECK(store.binding(QStringLiteral("library.refresh")).key ==
          QKeySequence(Qt::CTRL | Qt::Key_R));

    REQUIRE(store.set_enabled(QStringLiteral("library.refresh"), false));
    CHECK_FALSE(store.binding(QStringLiteral("library.refresh")).enabled);

    // 重置后回到默认
    store.reset_to_defaults();
    CHECK(store.binding(QStringLiteral("library.refresh")).key == QKeySequence(Qt::Key_F5));
    CHECK(store.binding(QStringLiteral("library.refresh")).enabled);
}

TEST_CASE("配置读写往返", "[command]")
{
    BindingStore store;
    store.set_defaults(sample_specs());
    REQUIRE(store.set_key(QStringLiteral("playback.play_pause"),
                          QKeySequence(Qt::CTRL | Qt::Key_Space)));
    REQUIRE(store.set_enabled(QStringLiteral("library.refresh"), false));

    const QJsonObject saved = store.save_to_json();

    BindingStore restored;
    restored.set_defaults(sample_specs());
    // ConfigManager 传入的是配置根对象: 包一层子键以覆盖真实路径
    QJsonObject root;
    root.insert(store.config_sub_key(), saved);
    restored.load_from_json(root);

    CHECK(restored.binding(QStringLiteral("playback.play_pause")).key ==
          QKeySequence(Qt::CTRL | Qt::Key_Space));
    CHECK_FALSE(restored.binding(QStringLiteral("library.refresh")).enabled);
    // 未写进配置的命令仍取默认值
    CHECK(restored.config_sub_key() == QStringLiteral("shortcuts"));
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
    CHECK(store.binding(QStringLiteral("library.refresh")).key == QKeySequence(Qt::Key_F5));
}
