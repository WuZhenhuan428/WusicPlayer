#include "service/command/command_conflicts.h"

#include <QKeySequence>
#include <QString>
#include <QVector>

#include <catch2/catch_test_macros.hpp>

using namespace wusic::commands;

namespace
{

KeyEntry entry(const QString& id, const QString& domain, int key)
{
    return {id, domain, QKeySequence(Qt::CTRL | Qt::Key(key))};
}

bool has_conflict(const QVector<CommandConflict>& conflicts, const QString& id,
                  const QString& other)
{
    for (const CommandConflict& conflict : conflicts) {
        if (conflict.id == id && conflict.conflicts_with == other) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("同一域内相同键位互相冲突", "[command]")
{
    const QVector<KeyEntry> entries = {
        entry(QStringLiteral("a.one"), QStringLiteral("app"), Qt::Key_S),
        entry(QStringLiteral("a.two"), QStringLiteral("app"), Qt::Key_S),
    };
    const QVector<CommandConflict> conflicts = find_conflicts(entries);

    REQUIRE(conflicts.size() == 2); // 双方都被标记
    CHECK(has_conflict(conflicts, QStringLiteral("a.one"), QStringLiteral("a.two")));
    CHECK(has_conflict(conflicts, QStringLiteral("a.two"), QStringLiteral("a.one")));
}

TEST_CASE("不同域不冲突", "[command]")
{
    const QVector<KeyEntry> entries = {
        entry(QStringLiteral("a.one"), QStringLiteral("app"), Qt::Key_S),
        entry(QStringLiteral("b.two"), QStringLiteral("widget:1a2b"), Qt::Key_S),
    };
    CHECK(find_conflicts(entries).isEmpty());
}

TEST_CASE("空键与无冲突域不参与", "[command]")
{
    KeyEntry empty{QStringLiteral("a.empty"), QStringLiteral("app"), QKeySequence()};
    KeyEntry unhosted{QStringLiteral("a.unhosted"), QString(), QKeySequence(Qt::Key_S)};
    KeyEntry normal = entry(QStringLiteral("a.normal"), QStringLiteral("app"), Qt::Key_S);

    CHECK(find_conflicts({empty, empty}).isEmpty());
    CHECK(find_conflicts({unhosted, normal}).isEmpty());
    CHECK(find_conflicts({}).isEmpty());
}

TEST_CASE("三个同键命令各自指向一个其他命令", "[command]")
{
    const QVector<KeyEntry> entries = {
        entry(QStringLiteral("a.one"), QStringLiteral("app"), Qt::Key_S),
        entry(QStringLiteral("a.two"), QStringLiteral("app"), Qt::Key_S),
        entry(QStringLiteral("a.three"), QStringLiteral("app"), Qt::Key_S),
    };
    const QVector<CommandConflict> conflicts = find_conflicts(entries);
    CHECK(conflicts.size() == 3);
    for (const CommandConflict& conflict : conflicts) {
        CHECK_FALSE(conflict.id == conflict.conflicts_with);
    }
}

TEST_CASE("冲突域: 全局命令共用一个域, 组件命令按宿主隔离", "[command]")
{
    // 两条全局命令同域 -> 会互相判重
    CHECK(conflict_domain(CommandScope::Application, nullptr) ==
          conflict_domain(CommandScope::Application, nullptr));
    CHECK_FALSE(conflict_domain(CommandScope::Application, nullptr).isEmpty());

    // 组件命令没宿主 = 装不上快捷键, 不参与冲突判定
    CHECK(conflict_domain(CommandScope::Component, nullptr).isEmpty());
}
