#include "controller/search_backend/library_search_backend.h"
#include "controller/playlist_controller.h"
#include "controller/search_backend/in_memory_search_backend.h"
#include "core/search_types.h"
#include "model/library/library_manager.h"
#include "model/playlist/playlist_manager.h"
#include "support/library_helpers.hpp"
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("LibrarySearchBackend: FTS5 搜索提示", "[search_backend]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    make_audio_file(music_dir.path(), "track song.mp3");
    make_audio_file(music_dir.path(), "other.flac");

    LibraryManager lib;
    QEventLoop loop;
    bool scanned = false;
    QObject::connect(&lib, &LibraryManager::sgn_scan_finished, &loop, [&]() {
        scanned = true;
        loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit); // 超时保护
    CHECK(lib.initialize(data_dir.filePath("lib.db")));
    lib.add_watched_folder(music_dir.path());
    loop.exec();
    CHECK(scanned);
    CHECK(lib.track_count() == 2);

    LibrarySearchBackend backend(&lib);
    SearchQuery query;
    query.keyword = "song";
    query.mode    = SearchQueryMode::Plain;
    auto hints    = backend.search(query);
    CHECK(hints.size() == 1);
    if (hints.size() == 1) {
        CHECK(hints[0].title == "track song.mp3");
        CHECK(!hints[0].track_id.is_null());
    }

    // 前缀模式
    query.mode    = SearchQueryMode::Prefix;
    query.keyword = "tra";
    hints         = backend.search(query);
    CHECK(hints.size() == 1);

    // 子串(前缀命中不了,FTS 兜底 LIKE %sub%)→ 仍应命中
    query.mode    = SearchQueryMode::Prefix;
    query.keyword = "ong";
    hints         = backend.search(query);
    CHECK(hints.size() == 1);
    if (hints.size() == 1) {
        CHECK(hints[0].title == "track song.mp3");
    }

    // 多 token:每个 token 前缀 AND
    query.mode    = SearchQueryMode::Prefix;
    query.keyword = "tra so";
    hints         = backend.search(query);
    CHECK(hints.size() == 1);
    if (hints.size() == 1) {
        CHECK(hints[0].title == "track song.mp3");
    }

    // 空关键字 → 无结果
    query.mode    = SearchQueryMode::Plain;
    query.keyword = "   ";
    hints         = backend.search(query);
    CHECK(hints.isEmpty());
}

TEST_CASE("InMemorySearchBackend: 搜索当前播放列表", "[search_backend]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    make_audio_file(music_dir.path(), "song one.mp3");
    make_audio_file(music_dir.path(), "other.mp3");

    // 库:扫描两个文件(假文件 → 库 meta.title 回退文件名)
    LibraryManager lib;
    QEventLoop loop;
    bool scanned = false;
    QObject::connect(&lib, &LibraryManager::sgn_scan_finished, &loop, [&]() {
        scanned = true;
        loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit); // 超时保护
    CHECK(lib.initialize(data_dir.filePath("lib.db")));
    lib.add_watched_folder(music_dir.path());
    loop.exec();
    CHECK(scanned);
    CHECK(lib.track_count() == 2);

    // 播放列表:两首库引用条目 + 一首外部条目(内联 meta)
    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("search_backend_playlist")));
    pm.set_library_manager(&lib);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(playlists.size() == 1);
    if (playlists.isEmpty()) {
        return;
    }
    const PlaylistId pid = playlists.first()->id();
    pm.add_track(pid, music_dir.path() + "/song one.mp3");
    pm.add_track(pid, music_dir.path() + "/other.mp3");

    Track ext         = Track::from_filepath("/mnt/music/ext song.mp3");
    ext.meta.title    = "Ext Song";
    ext.meta.artist   = "Artist";
    ext.meta.is_valid = true;
    auto pl           = pm.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);
    pl->add_track_object(ext);

    PlaylistController pc(&pm, nullptr, qApp);
    pc.switch_to_playlist(pid); // 设置当前列表(resolve_pid 无显式 pid 时使用)
    InMemorySearchBackend backend(&pc);
    backend.warmup(pid);

    // Plain:库引用条目命中(meta.title = 文件名)
    SearchQuery q;
    q.keyword = "one";
    q.mode    = SearchQueryMode::Plain;
    auto hits = backend.search(q);
    CHECK(hits.size() == 1);
    if (hits.size() == 1) {
        CHECK(hits[0].title == "song one.mp3");
        CHECK(hits[0].filepath == norm(music_dir.path() + "/song one.mp3"));
        CHECK(!hits[0].track_id.is_null()); // 库引用 → 库级身份
    }

    // 外部条目:filepath 播放依据 + track_id 为空
    q.keyword = "ext";
    hits      = backend.search(q);
    CHECK(hits.size() == 1);
    if (hits.size() == 1) {
        CHECK(hits[0].filepath == norm("/mnt/music/ext song.mp3"));
        CHECK(hits[0].track_id.is_null());
    }

    // 无命中 / 空关键字
    q.keyword = "zzz_no_such";
    CHECK(backend.search(q).isEmpty());
    q.keyword = "";
    CHECK(backend.search(q).isEmpty());

    // invalidate 后按需重建索引
    backend.invalidate(pid);
    q.keyword = "other";
    hits      = backend.search(q);
    CHECK(hits.size() == 1);
    if (hits.size() == 1) {
        CHECK(hits[0].filepath == norm(music_dir.path() + "/other.mp3"));
    }
    // 阶段6:条目身份 → 播放路径解析(播放经身份而非 filepath)
    const auto& pl_tracks = pl->get_tracks();
    CHECK(!pl_tracks.isEmpty());
    CHECK(pc.track_file_path(pl_tracks[0].entry_id) == norm(music_dir.path() + "/song one.mp3"));
    CHECK(pc.track_file_path(EntryId::create_uuid()).isEmpty());
}
