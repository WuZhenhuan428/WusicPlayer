#include "core/command/command_sort.h"

#include <QString>
#include <QVector>

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

using namespace wusic::commands;

namespace
{

CommandSpec make_spec(const QString& id, CommandGroup group, int order)
{
    CommandSpec spec;
    spec.id    = id;
    spec.group = group;
    spec.order = order;
    return spec;
}

} // namespace

TEST_CASE("展示顺序与注册顺序无关", "[command]")
{
    const QVector<CommandSpec> forward = {
        make_spec(QStringLiteral("library.refresh"), CommandGroup::Library, 10),
        make_spec(QStringLiteral("playback.play_pause"), CommandGroup::Playback, 10),
        make_spec(QStringLiteral("library.open_settings"), CommandGroup::Library, 20),
        make_spec(QStringLiteral("playback.stop"), CommandGroup::Playback, 20),
    };
    QVector<CommandSpec> reversed = forward;
    std::reverse(reversed.begin(), reversed.end());

    const QVector<CommandSpec> a = sorted_for_display(forward);
    const QVector<CommandSpec> b = sorted_for_display(reversed);

    REQUIRE(a.size() == b.size());
    for (int i = 0; i < a.size(); ++i) {
        CHECK(a.at(i).id == b.at(i).id);
    }

    // 分组顺序由 CommandGroup 的枚举值固定
    CHECK(a.at(0).id == QStringLiteral("playback.play_pause"));
    CHECK(a.at(1).id == QStringLiteral("playback.stop"));
    CHECK(a.at(2).id == QStringLiteral("library.refresh"));
    CHECK(a.at(3).id == QStringLiteral("library.open_settings"));

    // 入参不被修改
    CHECK(forward.at(0).id == QStringLiteral("library.refresh"));
}

TEST_CASE("组内 order 相同由 id 兜底", "[command]")
{
    const QVector<CommandSpec> specs = {
        make_spec(QStringLiteral("lyrics.toggle"), CommandGroup::Lyrics, 10),
        make_spec(QStringLiteral("lyrics.lock"), CommandGroup::Lyrics, 10),
    };
    const QVector<CommandSpec> sorted = sorted_for_display(specs);
    // id 字典序: "lyrics.lock" < "lyrics.toggle", 与输入顺序无关
    CHECK(sorted.at(0).id == QStringLiteral("lyrics.lock"));
    CHECK(sorted.at(1).id == QStringLiteral("lyrics.toggle"));
}

TEST_CASE("不同分组的同名 order 不互相干扰", "[command]")
{
    const QVector<CommandSpec> specs = {
        make_spec(QStringLiteral("window.minimize"), CommandGroup::Window, 100),
        make_spec(QStringLiteral("playback.stop"), CommandGroup::Playback, 100),
    };
    const QVector<CommandSpec> sorted = sorted_for_display(specs);
    CHECK(sorted.at(0).group == CommandGroup::Playback);
    CHECK(sorted.at(1).group == CommandGroup::Window);
}

TEST_CASE("重复 id 检测", "[command]")
{
    const QVector<CommandSpec> specs = {
        make_spec(QStringLiteral("a.one"), CommandGroup::Playback, 10),
        make_spec(QStringLiteral("a.two"), CommandGroup::Playback, 20),
        make_spec(QStringLiteral("a.one"), CommandGroup::Playback, 30),
        make_spec(QStringLiteral("a.one"), CommandGroup::Playback, 40),
        make_spec(QStringLiteral("a.two"), CommandGroup::Playback, 50),
    };
    // 每个重复 id 只报一次, 按首次出现顺序
    const QVector<QString> duplicates = duplicate_ids(specs);
    REQUIRE(duplicates.size() == 2);
    CHECK(duplicates.at(0) == QStringLiteral("a.one"));
    CHECK(duplicates.at(1) == QStringLiteral("a.two"));

    CHECK(duplicate_ids({}).isEmpty());
    CHECK(
        duplicate_ids({make_spec(QStringLiteral("a.one"), CommandGroup::Playback, 10)}).isEmpty());
}
