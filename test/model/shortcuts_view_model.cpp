#include "model/shortcuts_view_model/shortcuts_view_model.hpp"
#include "core/command/command_spec.h"
#include "model/shortcuts_view_model/shortcuts_types.hpp"

#include <QKeySequence>
#include <QString>
#include <QVector>

#include <catch2/catch_test_macros.hpp>

using namespace wusic;

namespace
{

shortcuts::CommandItem make_item(const QString& id, const QString& name, int order,
                                 const QKeySequence& key)
{
    shortcuts::CommandItem item;
    item.spec.id           = id;
    item.spec.display_name = name;
    item.spec.group        = commands::CommandGroup::Playback;
    item.spec.order        = order;
    item.key               = key;
    return item;
}

} // namespace

TEST_CASE("首次写入触发模型重置并暴露分组列", "[shortcuts_model]")
{
    ShortcutsViewModel model;
    int resets = 0;
    QObject::connect(&model, &QAbstractItemModel::modelReset, [&resets]() { ++resets; });

    model.set_items({make_item(QStringLiteral("playback.play_pause"),
                               QStringLiteral("Play / Pause"), 10, QKeySequence(Qt::Key_Space))});
    CHECK(resets == 1);
    REQUIRE(model.rowCount() == 1);
    CHECK(model.index(0, ShortcutsViewModel::ColActionName).data().toString() ==
          QStringLiteral("Play / Pause"));
    CHECK(model.index(0, ShortcutsViewModel::ColGroup).data().toString() ==
          QStringLiteral("Playback"));
    CHECK(model.index(0, 0).data(ShortcutsViewModel::RoleCommandId).toString() ==
          QStringLiteral("playback.play_pause"));
}

TEST_CASE("行集合不变时只对变化的行发 dataChanged", "[shortcuts_model]")
{
    ShortcutsViewModel model;
    model.set_items(
        {make_item(QStringLiteral("a.one"), QStringLiteral("One"), 10, QKeySequence(Qt::Key_F1)),
         make_item(QStringLiteral("a.two"), QStringLiteral("Two"), 20, QKeySequence(Qt::Key_F2))});

    int resets = 0;
    QVector<int> changed_rows;
    QObject::connect(&model, &QAbstractItemModel::modelReset, [&resets]() { ++resets; });
    QObject::connect(
        &model, &QAbstractItemModel::dataChanged, &model,
        [&changed_rows](const QModelIndex& top_left, const QModelIndex&, const QList<int>&) {
            changed_rows.push_back(top_left.row());
        });

    // 只改第二行的键位
    model.set_items(
        {make_item(QStringLiteral("a.one"), QStringLiteral("One"), 10, QKeySequence(Qt::Key_F1)),
         make_item(QStringLiteral("a.two"), QStringLiteral("Two"), 20,
                   QKeySequence(Qt::CTRL | Qt::Key_F2))});

    CHECK(resets == 0); // 不重置, 选中行与滚动位置得以保留
    REQUIRE(changed_rows.size() == 1);
    CHECK(changed_rows.at(0) == 1);
    CHECK(model.index(1, ShortcutsViewModel::ColKeySequence).data().toString() ==
          QKeySequence(Qt::CTRL | Qt::Key_F2).toString());
}

TEST_CASE("行集合变化时重置模型", "[shortcuts_model]")
{
    ShortcutsViewModel model;
    model.set_items(
        {make_item(QStringLiteral("a.one"), QStringLiteral("One"), 10, QKeySequence(Qt::Key_F1))});

    int resets = 0;
    QObject::connect(&model, &QAbstractItemModel::modelReset, [&resets]() { ++resets; });

    model.set_items(
        {make_item(QStringLiteral("a.one"), QStringLiteral("One"), 10, QKeySequence(Qt::Key_F1)),
         make_item(QStringLiteral("a.two"), QStringLiteral("Two"), 20, QKeySequence(Qt::Key_F2))});
    CHECK(resets == 1);
    CHECK(model.rowCount() == 2);
}

TEST_CASE("模型只读: 不提供编辑标记", "[shortcuts_model]")
{
    ShortcutsViewModel model;
    model.set_items(
        {make_item(QStringLiteral("a.one"), QStringLiteral("One"), 10, QKeySequence(Qt::Key_F1))});
    const Qt::ItemFlags flags = model.flags(model.index(0, ShortcutsViewModel::ColKeySequence));
    CHECK_FALSE(flags.testFlag(Qt::ItemIsEditable));
    CHECK(flags.testFlag(Qt::ItemIsSelectable));
}
