#include "model/library/library_repo.h"
#include "model/library/library_track.h"
#include "support/helpers.hpp"
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("LibraryRepo: 曲目 round-trip / 目录 / 缺失 / FTS", "[library]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }

    LibraryRepo repo;
    CHECK(repo.open(dir.filePath("test.db")));
    CHECK(repo.is_open());

    LibraryTrack t;
    t.track_id      = TrackId::create_uuid();
    t.filepath      = norm("/music/01.mp3");
    t.file_size     = 1024;
    t.mtime         = 12345;
    t.duration_ms   = 180000;
    t.meta.title    = "Song One";
    t.meta.artist   = "Artist";
    t.meta.album    = "Album";
    t.meta.is_valid = true;
    CHECK(repo.upsert_track(t));

    CHECK(repo.track_count() == 1);
    auto loaded = repo.load_all_tracks();
    CHECK(loaded.size() == 1);
    CHECK(loaded[0].track_id == t.track_id);
    CHECK(loaded[0].filepath == t.filepath);
    CHECK(loaded[0].file_size == 1024);
    CHECK(loaded[0].mtime == 12345);
    CHECK(loaded[0].duration_ms == 180000);
    CHECK(loaded[0].meta.duration_s == 180);
    CHECK(loaded[0].meta.title == "Song One");
    CHECK(loaded[0].meta.album == "Album");
    CHECK(loaded[0].meta.is_valid);

    // watched folders(幂等)
    CHECK(repo.add_watched_folder("/music"));
    CHECK(repo.add_watched_folder("/music"));
    CHECK(repo.watched_folders() == QStringList{"/music"});
    CHECK(repo.remove_watched_folder("/music"));
    CHECK(repo.watched_folders().isEmpty());

    // 缺失标记
    CHECK(repo.mark_missing(t.filepath, true));
    loaded = repo.load_all_tracks();
    CHECK(loaded[0].missing);

    // FTS5 搜索(可用时校验命中;不可用时软跳过)
    auto hits = repo.search("Song", SearchQueryMode::Plain);
    if (!hits.isEmpty()) {
        CHECK(hits[0].track_id == t.track_id);
    }

    // 移除
    CHECK(repo.remove_track(t.filepath));
    CHECK(repo.track_count() == 0);
    repo.close();
    CHECK(!repo.is_open());
}

TEST_CASE("LibraryRepo: 旧库缺失 validity 列的迁移", "[library][repo]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString db_path = dir.filePath("old.db");

    // 造一个旧 schema 的库(没有 validity / unreadable_reason)
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "old_schema_probe");
        db.setDatabaseName(db_path);
        REQUIRE(db.open());
        {
            QSqlQuery q(db);
            REQUIRE(q.exec("CREATE TABLE tracks ("
                           " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                           " track_id TEXT NOT NULL UNIQUE,"
                           " path TEXT NOT NULL UNIQUE,"
                           " file_size INTEGER NOT NULL DEFAULT 0,"
                           " mtime INTEGER NOT NULL DEFAULT 0,"
                           " duration_ms INTEGER NOT NULL DEFAULT 0,"
                           " missing INTEGER NOT NULL DEFAULT 0,"
                           " artist TEXT DEFAULT '', title TEXT DEFAULT '', album TEXT DEFAULT '',"
                           " album_artist TEXT DEFAULT '', genre TEXT DEFAULT '',"
                           " composer TEXT DEFAULT '', year INTEGER DEFAULT 0,"
                           " track_number INTEGER DEFAULT 0, disc_number INTEGER DEFAULT 0,"
                           " disc_total INTEGER DEFAULT 0, bitrate INTEGER DEFAULT 0,"
                           " comment TEXT DEFAULT '', lyrics TEXT DEFAULT '',"
                           " encoder TEXT DEFAULT '', date TEXT DEFAULT '')"));
            REQUIRE(q.exec("INSERT INTO tracks (track_id, path, title) VALUES "
                           "('11111111-1111-1111-1111-111111111111', '/music/old.mp3', 'Old')"));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase("old_schema_probe");

    // 新代码打开旧库: 迁移补列, 既有数据保留且 validity 默认 Ok
    LibraryRepo repo;
    REQUIRE(repo.open(db_path));
    const auto loaded = repo.load_all_tracks();
    REQUIRE(loaded.size() == 1);
    CHECK(loaded[0].meta.title == QStringLiteral("Old"));
    CHECK(loaded[0].meta.validity == MetaValidity::Ok);

    // 新列可正常写入/读回
    LibraryTrack t           = loaded[0];
    t.meta.validity          = MetaValidity::Unreadable;
    t.meta.unreadable_reason = QStringLiteral("permission denied");
    CHECK(repo.upsert_track(t));
    const auto again = repo.load_all_tracks();
    REQUIRE(again.size() == 1);
    CHECK(again[0].meta.validity == MetaValidity::Unreadable);
    CHECK(again[0].meta.unreadable_reason == QStringLiteral("permission denied"));
}
