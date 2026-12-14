#include "model/library/library_manager.h"
#include "model/library/library_repo.h"
#include "model/library/library_track.h"
#include "model/playlist/playlist_manager.h"
#include "support/library_helpers.hpp"
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("LibraryManager: 扫描与重启恢复", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    make_audio_file(music_dir.path(), "m1.mp3");
    make_audio_file(music_dir.path(), "m2.flac");

    LibraryManager mgr;
    QEventLoop loop;
    bool finished = false;
    QObject::connect(&mgr, &LibraryManager::sgn_scan_finished, &loop, [&]() {
        finished = true;
        loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit); // 超时保护

    CHECK(mgr.initialize(data_dir.filePath("lib.db")));
    mgr.add_watched_folder(music_dir.path()); // 触发异步扫描
    loop.exec();

    CHECK(finished);
    CHECK(mgr.track_count() == 2);
    const QString p = norm(music_dir.path() + "/m1.mp3");
    auto found      = mgr.track_by_path(p);
    CHECK(found != nullptr);
    CHECK(mgr.watched_folders() == QStringList{norm(music_dir.path())});

    // 重新初始化:从数据库恢复
    LibraryManager mgr2;
    CHECK(mgr2.initialize(data_dir.filePath("lib.db")));
    CHECK(mgr2.track_count() == 2);
    CHECK(mgr2.track_by_path(p) != nullptr);
}

TEST_CASE("LibraryManager: 路径变化迁移条目", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    const QString dbpath = data_dir.filePath("lib.db");
    const QString oldp   = make_audio_file(music_dir.path(), "a.mp3");
    const QString other  = make_audio_file(music_dir.path(), "b.flac");
    const QString newp   = music_dir.path() + "/moved/a.mp3";
    QDir().mkpath(music_dir.path() + "/moved");

    TrackId id_a;
    {
        LibraryManager mgr;
        CHECK(mgr.initialize(dbpath));
        CHECK(scan_and_wait(mgr, [&]() { mgr.add_watched_folder(music_dir.path()); }));
        CHECK(mgr.track_count() == 2);
        const auto before = mgr.track_by_path(norm(oldp));
        CHECK(before != nullptr);
        if (!before) {
            return;
        }
        id_a = before->track_id;

        CHECK(QFile::rename(oldp, newp));
        CHECK(scan_and_wait(mgr, [&]() { mgr.start_scan(); }));

        CHECK(mgr.track_count() == 2); // 不产生重复条目
        CHECK(mgr.track_by_path(norm(oldp)) == nullptr);
        const auto after = mgr.track_by_path(norm(newp));
        CHECK(after != nullptr);
        CHECK((after && after->track_id == id_a));
        CHECK(!mgr.track_by_id(id_a)->missing);
        CHECK(mgr.track_by_path(norm(other)) != nullptr);
    }

    // 落库结果:旧路径行被删除,新路径行沿用原 TrackId
    LibraryRepo repo;
    CHECK(repo.open(dbpath));
    const auto rows = repo.load_all_tracks();
    CHECK(rows.size() == 2);
    bool has_old = false;
    bool has_new = false;
    for (const auto& r : rows) {
        if (r.filepath == norm(oldp)) {
            has_old = true;
        }
        if (r.filepath == norm(newp)) {
            has_new = true;
            CHECK(r.track_id == id_a);
        }
    }
    CHECK(!has_old);
    CHECK(has_new);
}

TEST_CASE("LibraryManager: 重叠扫描请求合并", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    const QString p = norm(make_audio_file(music_dir.path(), "c.mp3"));
    make_audio_file(music_dir.path(), "d.flac");

    LibraryManager mgr;
    CHECK(mgr.initialize(data_dir.filePath("lib.db")));

    int finished_count = 0;
    TrackId first_id;
    QEventLoop loop;
    const auto conn = QObject::connect(&mgr, &LibraryManager::sgn_scan_finished, &loop, [&]() {
        ++finished_count;
        if (finished_count == 1) {
            const auto t = mgr.track_by_path(p);
            if (t) {
                first_id = t->track_id;
            }
        }
        if (finished_count >= 2) {
            loop.quit();
        }
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);

    mgr.add_watched_folder(music_dir.path()); // 扫描 1
    mgr.start_scan();                         // 扫描 2:与扫描 1 重叠
    loop.exec();
    QObject::disconnect(conn);

    CHECK(finished_count >= 2);
    CHECK(!first_id.is_null());
    const auto after = mgr.track_by_path(p);
    CHECK(after != nullptr);
    CHECK((after && after->track_id == first_id)); // 未变化的文件身份不变
    CHECK(mgr.track_count() == 2);
}

TEST_CASE("LibraryManager: 跨监控目录移动", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir root1;
    QTemporaryDir root2;
    CHECK(data_dir.isValid());
    CHECK(root1.isValid());
    CHECK(root2.isValid());
    if (!data_dir.isValid() || !root1.isValid() || !root2.isValid()) {
        return;
    }
    const QString dbpath = data_dir.filePath("lib.db");
    const QString src    = make_audio_file(root1.path(), "x.mp3");
    const QString dst    = root2.path() + "/x.mp3";

    LibraryManager mgr;
    CHECK(mgr.initialize(dbpath));
    CHECK(scan_and_wait(mgr, [&]() { mgr.add_watched_folder(root1.path()); }));
    CHECK(scan_and_wait(mgr, [&]() { mgr.add_watched_folder(root2.path()); }));
    const auto before = mgr.track_by_path(norm(src));
    CHECK(before != nullptr);
    if (!before) {
        return;
    }
    const TrackId id = before->track_id;

    CHECK(QFile::rename(src, dst));
    // 仅扫描目标目录:旧目录条目靠"移动识别"迁移, 而非先标记缺失后新增
    mgr.scan_folder(root2.path());
    CHECK((wait_until([&]() {
        const auto t = mgr.track_by_path(norm(dst));
        return t != nullptr && mgr.track_by_path(norm(src)) == nullptr;
    })));
    const auto after = mgr.track_by_path(norm(dst));
    CHECK(after != nullptr);
    CHECK((after && after->track_id == id));
    CHECK(mgr.track_by_path(norm(src)) == nullptr);
    CHECK(wait_until([&]() { return mgr.track_count() == 1; }));
    CHECK(mgr.track_count() == 1);
}

TEST_CASE("LibraryManager: 文件恢复自动清除缺失", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    QTemporaryDir outside;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    CHECK(outside.isValid());
    if (!data_dir.isValid() || !music_dir.isValid() || !outside.isValid()) {
        return;
    }
    const QString dbpath = data_dir.filePath("lib.db");
    make_audio_file(music_dir.path(), "keep.flac");
    const QString p    = make_audio_file(music_dir.path(), "back.flac");
    const QString away = outside.path() + "/back.flac";

    LibraryManager mgr;
    CHECK(mgr.initialize(dbpath));
    CHECK(scan_and_wait(mgr, [&]() { mgr.add_watched_folder(music_dir.path()); }));
    const auto before = mgr.track_by_path(norm(p));
    CHECK(before != nullptr);
    if (!before) {
        return;
    }
    const TrackId id = before->track_id;

    // 移到监控目录外: 增量扫描只标缺失
    CHECK(QFile::rename(p, away));
    mgr.scan_folder(music_dir.path());
    CHECK((wait_until([&]() {
        const auto t = mgr.track_by_path(norm(p));
        return t != nullptr && t->missing;
    })));

    // 移回原路径(大小/mtime 不变): 必须自动恢复, 而不是永远标灰
    CHECK(QFile::rename(away, p));
    mgr.scan_folder(music_dir.path());
    CHECK((wait_until([&]() {
        const auto t = mgr.track_by_path(norm(p));
        return t != nullptr && !t->missing;
    })));
    const auto back = mgr.track_by_path(norm(p));
    CHECK(back != nullptr);
    CHECK((back && back->track_id == id));
    CHECK(mgr.track_count() == 2);
    CHECK(mgr.missing_roots().isEmpty()); // 根目录始终可用, 不应误判
}

TEST_CASE("LibraryManager: 目录改名往返刷新无残留", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    const QString dbpath = data_dir.filePath("lib.db");
    QDir().mkpath(music_dir.path() + "/album");
    const QString p = make_audio_file(music_dir.path() + "/album", "song.flac");
    make_audio_file(music_dir.path(), "keep.flac");
    const QString dir_orig = music_dir.path() + "/album";
    const QString dir_test = music_dir.path() + "/album_test";
    const QString p2       = dir_test + "/song.flac";

    LibraryManager mgr;
    CHECK(mgr.initialize(dbpath));
    CHECK(scan_and_wait(mgr, [&]() { mgr.add_watched_folder(music_dir.path()); }));
    CHECK(mgr.track_count() == 2);
    const auto first = mgr.track_by_path(norm(p));
    CHECK(first != nullptr);
    if (!first) {
        return;
    }
    const TrackId id = first->track_id;

    // 改名 → 刷新: 身份迁移, 条目数不变
    CHECK(QFile::rename(dir_orig, dir_test));
    mgr.start_scan();
    CHECK(wait_until([&]() { return mgr.track_by_path(norm(p2)) != nullptr; }));
    CHECK(mgr.track_count() == 2);
    CHECK(mgr.track_by_path(norm(p)) == nullptr);
    const auto moved = mgr.track_by_path(norm(p2));
    CHECK(moved != nullptr);
    CHECK((moved && moved->track_id == id));

    // 改回 → 刷新: 仍只有两条, 无重复、无失效条目
    CHECK(QFile::rename(dir_test, dir_orig));
    mgr.start_scan();
    CHECK((wait_until([&]() {
        const auto t = mgr.track_by_path(norm(p));
        return t != nullptr && !t->missing;
    })));
    CHECK(mgr.track_count() == 2);
    CHECK(mgr.track_by_path(norm(p2)) == nullptr);
    const auto back = mgr.track_by_path(norm(p));
    CHECK(back != nullptr);
    CHECK((back && back->track_id == id));
    CHECK((back && !back->missing));

    // 落库校验: 无 missing 行、无重复路径
    LibraryRepo peek;
    CHECK(peek.open(dbpath));
    const auto rows = peek.load_all_tracks();
    CHECK(rows.size() == 2);
    for (const auto& r : rows) {
        CHECK(!r.missing);
    }
}

TEST_CASE("LibraryManager: 刷新清理失效条目", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    const QString dbpath = data_dir.filePath("lib.db");
    const QString keep   = make_audio_file(music_dir.path(), "keep.flac");
    const QString gone   = make_audio_file(music_dir.path(), "gone.mp3");

    LibraryManager mgr;
    CHECK(mgr.initialize(dbpath));
    CHECK(scan_and_wait(mgr, [&]() { mgr.add_watched_folder(music_dir.path()); }));
    CHECK(mgr.track_count() == 2);

    CHECK(QFile::remove(gone));
    mgr.start_scan(); // 全量对账
    CHECK(wait_until([&]() { return mgr.track_by_path(norm(gone)) == nullptr; }));
    CHECK(mgr.track_count() == 1);
    CHECK(mgr.track_by_path(norm(keep)) != nullptr);
    CHECK(mgr.last_scan_removed() == 1);
    CHECK(mgr.missing_roots().isEmpty());

    // 落库确认
    LibraryRepo repo;
    CHECK(repo.open(dbpath));
    const auto rows = repo.load_all_tracks();
    CHECK(rows.size() == 1);
    if (rows.size() == 1) {
        CHECK(rows[0].filepath == norm(keep));
    }
}

TEST_CASE("LibraryManager: 刷新合并历史重复条目", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    const QString dbpath = data_dir.filePath("lib.db");
    const QString oldp   = music_dir.path() + "/song.flac"; // 历史失效路径
    const QString newp   = music_dir.path() + "/sub/song.flac";
    QDir().mkpath(music_dir.path() + "/sub");
    CHECK(!make_audio_file(music_dir.path() + "/sub", "song.flac").isEmpty());

    // 用扫描器取到与磁盘一致的真实 size/mtime, 构造"旧条目 + 新条目"的历史库状态
    LibraryScanner scanner;
    QVector<TrackUpdate> updates;
    QObject::connect(&scanner, &LibraryScanner::sgn_batch_ready, &scanner,
                     [&](const QVector<TrackUpdate>& batch) {
                         for (const auto& u : batch) {
                             updates.append(u);
                         }
                     });
    scanner.start_scan({music_dir.path()}, LibrarySnapshot{});
    CHECK(updates.size() == 1);
    if (updates.size() != 1) {
        return;
    }
    const LibraryTrack live = updates[0].track;

    LibraryRepo repo;
    CHECK(repo.open(dbpath));
    CHECK(repo.add_watched_folder(norm(music_dir.path())));
    CHECK(repo.upsert_track(live));
    LibraryTrack stale = live;
    stale.track_id     = TrackId::create_uuid();
    stale.filepath     = norm(oldp);
    stale.missing      = true;
    CHECK(repo.upsert_track(stale));
    repo.close();

    LibraryManager mgr;
    CHECK(mgr.initialize(dbpath));
    CHECK(mgr.track_count() == 2);

    // 播放列表: 一条引用失效身份 + 两条用户有意重复添加的存活条目
    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("lib_manager_track_merge")));
    pm.set_library_manager(&mgr);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(!playlists.isEmpty());
    if (playlists.isEmpty()) {
        return;
    }
    const PlaylistId pid = playlists.last()->id();
    CHECK(pm.add_library_tracks(pid, {stale.track_id}) == 1);
    CHECK(pm.add_library_tracks(pid, {live.track_id, live.track_id}) == 2);
    auto tracks = playlists.last()->get_tracks();
    CHECK(tracks.size() == 3);
    CHECK(tracks[0].library_track_id == stale.track_id);
    CHECK(tracks[0].missing);

    // 刷新: 失效条目删除, 身份合并到存活条目(重复条目只清理合并产生的那条)
    mgr.start_scan();
    CHECK(wait_until([&]() { return mgr.track_by_id(stale.track_id) == nullptr; }));
    CHECK(mgr.track_count() == 1);
    CHECK(mgr.track_by_id(live.track_id) != nullptr);
    CHECK(mgr.last_scan_removed() == 1);
    CHECK(mgr.last_scan_merged() == 1);

    tracks = playlists.last()->get_tracks();
    CHECK(tracks.size() == 2); // 用户有意添加的两条保留
    for (const auto& t : tracks) {
        CHECK(t.library_track_id == live.track_id);
        CHECK(t.filepath == norm(newp));
        CHECK(!t.missing);
    }
}

TEST_CASE("LibraryManager: 根目录缺失独立标注", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    const QString dbpath = data_dir.filePath("lib.db");
    const QString p      = make_audio_file(music_dir.path(), "r.flac");

    LibraryManager mgr;
    CHECK(mgr.initialize(dbpath));
    CHECK(scan_and_wait(mgr, [&]() { mgr.add_watched_folder(music_dir.path()); }));
    CHECK(mgr.track_count() == 1);
    CHECK(mgr.missing_roots().isEmpty());

    // 模拟未挂载/挂载点内容不可见: 音频全部消失但目录仍在
    CHECK(QFile::remove(p));
    mgr.start_scan();
    CHECK(wait_until([&]() { return !mgr.missing_roots().isEmpty(); }));

    CHECK(mgr.missing_roots() == QStringList{norm(music_dir.path())});
    CHECK(mgr.track_count() == 1); // 不清理
    const auto kept = mgr.track_by_path(norm(p));
    CHECK(kept != nullptr);
    CHECK((kept && !kept->missing)); // 不混用曲目缺失
    CHECK(mgr.last_scan_removed() == 0);

    // 根缺失状态在库中独立持久化(与曲目 missing 列无关)
    {
        LibraryRepo peek;
        CHECK(peek.open(dbpath));
        CHECK(peek.missing_roots() == QStringList{norm(music_dir.path())});
        const auto rows = peek.load_all_tracks();
        CHECK(rows.size() == 1);
        CHECK((rows.size() == 1 && !rows[0].missing));
    }

    // 根目录恢复: 标注清除, 曲目正常更新
    CHECK(!make_audio_file(music_dir.path(), "r.flac").isEmpty());
    mgr.start_scan();
    CHECK(wait_until([&]() { return mgr.missing_roots().isEmpty(); }));
    CHECK(mgr.track_count() == 1);
    const auto back = mgr.track_by_path(norm(p));
    CHECK(back != nullptr);
    CHECK((back && !back->missing));
    {
        LibraryRepo peek;
        CHECK(peek.open(dbpath));
        CHECK(peek.missing_roots().isEmpty()); // 恢复后标注清除并落库
    }
}
