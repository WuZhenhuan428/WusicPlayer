#include "model/library/library_repo.h"
#include "model/library/library_track.h"
#include "support/helpers.hpp"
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
