#include "service/pending_tag_store.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("PendingTagStore: 只存 delta 的 journal 往返", "[service][tag_writeback]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString journal = dir.path() + "/pending.json";

    {
        PendingTagStore store(journal);
        PendingEdit e;
        e.path       = "/music/a.flac";
        e.base_size  = 1234;
        e.base_mtime = 99;
        e.origin     = "property";
        e.delta.insert("TITLE", {"New title"});
        e.delta.insert("LYRICS", {"line1\nline2"});
        store.upsert(e);
        CHECK(store.size() == 1);
        CHECK(store.save());
        // journal 里不应该出现任何 staging/临时文件路径
        CHECK(!store.find(e.path).path.contains("wusic-edit"));
    }

    PendingTagStore reloaded(journal);
    CHECK(reloaded.load());
    CHECK(reloaded.size() == 1);
    const PendingEdit e = reloaded.find("/music/a.flac");
    REQUIRE(!e.is_null());
    CHECK(e.base_size == 1234);
    CHECK(e.base_mtime == 99);
    CHECK(e.origin == "property");
    CHECK(e.delta.value("TITLE") == QStringList{"New title"});
    CHECK(e.delta.value("LYRICS").size() == 1);
}

TEST_CASE("PendingTagStore: 同路径多次保存合并 delta", "[service][tag_writeback]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    PendingTagStore store(dir.path() + "/pending.json");

    PendingEdit first;
    first.path       = "/music/a.flac";
    first.base_size  = 10;
    first.base_mtime = 20;
    first.delta.insert("LYRICS", {"draft"});
    store.upsert(first);

    PendingEdit second;
    second.path = "/music/a.flac";
    second.delta.insert("ARTIST", {"Someone"});
    second.delta.insert("LYRICS", {"final"}); // 逐键 last-write-wins
    store.upsert(second);

    const PendingEdit merged = store.find(first.path);
    CHECK(store.size() == 1);
    CHECK(merged.delta.value("LYRICS") == QStringList{"final"});
    CHECK(merged.delta.value("ARTIST") == QStringList{"Someone"});
    // 基线只在首次保存时确定
    CHECK(merged.base_size == 10);
    CHECK(merged.base_mtime == 20);

    // 空 value list 表示删除该键, 需要原样保留
    PendingEdit third;
    third.path = "/music/a.flac";
    third.delta.insert("COMMENT", {});
    store.upsert(third);
    CHECK(store.find(first.path).delta.contains("COMMENT"));
    CHECK(store.find(first.path).delta.value("COMMENT").isEmpty());
}

TEST_CASE("PendingTagStore: 删除与清空", "[service][tag_writeback]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    PendingTagStore store(dir.path() + "/pending.json");

    PendingEdit e;
    e.path = "/music/a.flac";
    e.delta.insert("TITLE", {"x"});
    store.upsert(e);
    CHECK(store.contains(e.path));
    CHECK(store.remove(e.path));
    CHECK(!store.contains(e.path));
    CHECK(store.size() == 0);
}
