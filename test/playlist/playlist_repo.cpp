#include "model/playlist/playlist_repo.h"
#include "model/playlist/playlist.h"
#include "support/helpers.hpp"
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("PlaylistRepo: 序列化 round-trip", "[playlist]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_roundtrip"));

    PlaylistRepo repo(nullptr, cache_dir);
    PlaylistId pid = repo.create_list();
    CHECK(!pid.is_null());
    auto pl = repo.find_playlist_by_id(pid);
    CHECK(pl != nullptr);
    if (!pl) {
        return;
    }

    Track t1 = pl->add_track("/music/album/01.mp3");
    TrackMetaData meta;
    meta.title    = "Song One";
    meta.artist   = "Artist";
    meta.album    = "Album";
    meta.is_valid = true;
    pl->update_track_meta(t1.entry_id, meta);

    pl->add_track("/music/album/02.flac");

    // 一个库条目
    Track lib;
    lib.library_track_id = TrackId::create_uuid();
    lib.source           = TrackSource::Library;
    lib.filepath         = "/music/album/03.ogg";
    lib.missing          = true;
    pl->add_track_object(lib);

    const QString file = dir.filePath("roundtrip.wcpl");
    repo.save_list(pid, file);
    CHECK(QFile::exists(file));

    PlaylistRepo repo2(nullptr, cache_dir);
    PlaylistId new_pid = repo2.load_list(file);
    CHECK(!new_pid.is_null());
    auto loaded = repo2.find_playlist_by_id(new_pid);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    CHECK(loaded->track_count() == 3u);

    const QVector<Track>& tracks = loaded->get_tracks();
    // 身份保持
    CHECK(tracks[0].entry_id == t1.entry_id);
    CHECK(tracks[0].filepath == utils::path::normalize_path("/music/album/01.mp3"));
    CHECK(tracks[0].source == TrackSource::External);
    CHECK(tracks[0].meta.is_valid);
    CHECK(tracks[0].meta.title == "Song One");
    CHECK(tracks[0].meta.album == "Album");
    CHECK(tracks[0].meta.filepath == tracks[0].filepath);

    // 库条目 round-trip
    CHECK(tracks[2].library_track_id == lib.library_track_id);
    CHECK(tracks[2].source == TrackSource::Library);
    CHECK(tracks[2].missing);
    CHECK(tracks[2].filepath == utils::path::normalize_path("/music/album/03.ogg"));
}

TEST_CASE("PlaylistRepo: 异步批处理加载", "[playlist]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }

    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_batch"));
    PlaylistRepo repo(nullptr, cache_dir);
    PlaylistId pid = repo.create_list();
    auto pl        = repo.find_playlist_by_id(pid);
    CHECK(pl != nullptr);
    if (!pl) {
        return;
    }
    pl->add_track("/music/a.mp3");
    pl->add_track("/music/b.flac");

    const QString file = dir.filePath("batch.wcpl");
    repo.save_list(pid, file);

    PlaylistRepo repo2(nullptr, cache_dir);
    QEventLoop loop;
    bool finished = false;
    QObject::connect(&repo2, &PlaylistRepo::sgn_playlist_load_finished, &loop,
                     [&](const PlaylistId&) {
                         finished = true;
                         loop.quit();
                     });

    PlaylistId new_pid = repo2.load_list_batched(file, 10);
    CHECK(!new_pid.is_null());

    QTimer::singleShot(3000, &loop, &QEventLoop::quit); // 超时保护
    loop.exec();

    CHECK(finished);
    auto loaded = repo2.find_playlist_by_id(new_pid);
    CHECK(loaded != nullptr);
    if (loaded) {
        CHECK(loaded->track_count() == 2u);
    }
}

TEST_CASE("PlaylistRepo: 旧格式兼容", "[playlist]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }

    QJsonObject root;
    root["schemaVersion"] = 1;
    root["id"]            = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee";
    root["name"]          = "legacy";
    QJsonArray tracks;
    QJsonObject t;
    t["id"]       = "11111111-2222-3333-4444-555555555555";
    t["filepath"] = "/music/legacy.mp3";
    tracks.append(t);
    root["tracks"]     = tracks;

    const QString file = dir.filePath("legacy.wcpl");
    QFile f(file);
    CHECK(f.open(QIODevice::WriteOnly));
    if (f.isOpen()) {
        f.write(QJsonDocument(root).toJson());
        f.close();
    }

    PlaylistRepo repo(nullptr, playlist_cache_dir(QStringLiteral("repo_legacy")));
    PlaylistId pid = repo.load_list(file);
    CHECK(!pid.is_null());
    auto pl = repo.find_playlist_by_id(pid);
    CHECK(pl != nullptr);
    if (!pl) {
        return;
    }
    CHECK(pl->track_count() == 1u);
    const QVector<Track>& tr = pl->get_tracks();
    CHECK(!tr[0].entry_id.is_null());
    // 旧格式 "id" 语义即条目身份:复用而非重新分配,保证恢复播放等引用不失效
    CHECK(tr[0].entry_id == EntryId("11111111-2222-3333-4444-555555555555"));
    CHECK(tr[0].filepath == utils::path::normalize_path("/music/legacy.mp3"));
    CHECK(tr[0].source == TrackSource::External);
}

TEST_CASE("PlaylistRepo: 清理缺失曲目并应用", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_missing_cleanup"));

    // 真实存在的正常文件(清理判定基于文件可达性, 必须真实存在才不会被误删)
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString path_ok          = dir.filePath(QStringLiteral("ok.mp3"));
    const QString path_lib_missing = dir.filePath(QStringLiteral("lib_missing.mp3"));
    const QString path_ext_gone    = dir.filePath(QStringLiteral("external_gone.mp3"));
    {
        QFile f(path_ok);
        if (f.open(QIODevice::WriteOnly)) {
            f.write("x");
        }
    }
    CHECK(QFileInfo::exists(path_ok));
    CHECK(!QFileInfo::exists(path_lib_missing));
    CHECK(!QFileInfo::exists(path_ext_gone));

    PlaylistId pid;
    {
        PlaylistRepo repo(nullptr, cache_dir);
        pid = repo.create_list();
        CHECK(!pid.is_null());
        auto pl = repo.find_playlist_by_id(pid);
        CHECK(pl != nullptr);

        // 1 首正常 + 2 首缺失:
        //  - lib_miss: 显式 missing 标记(库引用)
        //  - ext_gone: 外部条目, 从未标 missing, 但文件实际不存在(最易被漏清的场景)
        pl->add_track(path_ok);
        Track lib_miss   = Track::from_filepath(path_lib_missing);
        lib_miss.missing = true;
        pl->add_track_object(lib_miss);
        Track ext_gone   = Track::from_filepath(path_ext_gone);
        ext_gone.missing = false; // 外部缺失: 标志从未被设置
        pl->add_track_object(ext_gone);
        CHECK(pl->track_count() == 3u);
        repo.save_list_to_cache(pl); // 保存 3 首

        // "清理标灰曲目": 应同时清除显式缺失与文件实际不存在的条目
        const int removed = pl->remove_missing_tracks();
        CHECK(removed == 2);
        CHECK(pl->track_count() == 1u);
        repo.save_list_to_cache(pl); // 保存, 只剩 1 首
    }

    // 模拟重启: 从磁盘重新加载, pid 应保持一致(序列化含 uuid)
    {
        PlaylistRepo repo2(nullptr, cache_dir);
        repo2.load_cache();
        bool found      = false;
        long long count = -1;
        for (const auto& p : repo2.get_lists()) {
            if (p->id() == pid) {
                found = true;
                count = static_cast<long long>(p->track_count());
                break;
            }
        }
        CHECK(found);
        CHECK(count == 1); // 缺失项已从持久化文件中删除
    }
}

TEST_CASE("PlaylistRepo: 列表集合变化与列表内容变化使用不同信号", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_signal_split"));
    PlaylistRepo repo(nullptr, cache_dir);

    int set_changed     = 0;
    int content_changed = 0;
    PlaylistId content_pid;
    QObject::connect(&repo, &PlaylistRepo::sgn_playlist_set_changed, &repo, [&] { ++set_changed; });
    QObject::connect(&repo, &PlaylistRepo::sgn_playlist_content_changed, &repo,
                     [&](const PlaylistId& pid) {
                         ++content_changed;
                         content_pid = pid;
                     });

    const PlaylistId pid = repo.create_list();
    REQUIRE(!pid.is_null());
    CHECK(set_changed == 1);
    CHECK(content_changed == 0);

    repo.rename_list(pid, QStringLiteral("renamed"));
    CHECK(set_changed == 2);
    CHECK(content_changed == 0);

    repo.add_track_to_playlist(pid, QStringLiteral("/music/split/a.mp3"));
    CHECK(set_changed == 2);
    CHECK(content_changed == 1);
    CHECK(content_pid == pid);

    repo.add_track_object(pid, Track::from_filepath(QStringLiteral("/music/split/b.mp3")));
    CHECK(set_changed == 2);
    CHECK(content_changed == 2);
    CHECK(content_pid == pid);

    repo.reorder_lists({pid});
    CHECK(set_changed == 3);
    CHECK(content_changed == 2);

    repo.copy_list(pid);
    CHECK(set_changed == 4);
    CHECK(content_changed == 2);

    repo.remove_list(pid);
    CHECK(set_changed == 5);
    CHECK(content_changed == 2);
}

TEST_CASE("PlaylistRepo: 列表顺序持久化并随增删重排更新", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_order"));
    PlaylistId pid_a;
    PlaylistId pid_b;
    PlaylistId pid_c;
    PlaylistId pid_d;
    {
        PlaylistRepo repo(nullptr, cache_dir);
        pid_a = repo.create_list();
        pid_b = repo.create_list();
        pid_c = repo.create_list();
        REQUIRE(!pid_a.is_null());
        REQUIRE(!pid_b.is_null());
        REQUIRE(!pid_c.is_null());

        repo.rename_list(pid_a, QStringLiteral("A"));
        repo.rename_list(pid_b, QStringLiteral("B"));
        repo.rename_list(pid_c, QStringLiteral("C"));
        repo.reorder_lists({pid_c, pid_a, pid_b});
        CHECK(QFile::exists(cache_dir + QStringLiteral("/playlists.index")));
    }

    // 重新打开缓存目录: 顺序应与重排后的内存顺序一致
    {
        PlaylistRepo repo(nullptr, cache_dir);
        repo.load_cache();
        const auto& lists = repo.get_lists();
        REQUIRE(lists.size() == 3);
        CHECK(lists.at(0)->id() == pid_c);
        CHECK(lists.at(1)->id() == pid_a);
        CHECK(lists.at(2)->id() == pid_b);

        // 删除与新建后再次重启, 顺序保持最新状态
        repo.remove_list(pid_c);
        pid_d = repo.create_list();
        REQUIRE(!pid_d.is_null());
        repo.reorder_lists({pid_d, pid_b, pid_a});
    }
    {
        PlaylistRepo repo(nullptr, cache_dir);
        repo.load_cache();
        const auto& lists = repo.get_lists();
        REQUIRE(lists.size() == 3);
        CHECK(lists.at(0)->id() == pid_d);
        CHECK(lists.at(1)->id() == pid_b);
        CHECK(lists.at(2)->id() == pid_a);
    }
}

TEST_CASE("PlaylistRepo: 列表索引缺失或含已删 id 时不丢失列表", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_order_fallback"));
    PlaylistId pid_a;
    PlaylistId pid_b;
    PlaylistId pid_c;
    {
        PlaylistRepo repo(nullptr, cache_dir);
        pid_a = repo.create_list();
        pid_b = repo.create_list();
        pid_c = repo.create_list();
        REQUIRE(!pid_a.is_null());
        REQUIRE(!pid_b.is_null());
        REQUIRE(!pid_c.is_null());
    }

    // 索引只写 B 与一个已不存在的 id: 其余列表按磁盘顺序追加, 不能丢失
    {
        const PlaylistId stale = PlaylistId::create_uuid();
        QJsonArray arr;
        arr.append(pid_b.to_string_without_brace());
        arr.append(stale.to_string_without_brace());
        QFile index(cache_dir + QStringLiteral("/playlists.index"));
        REQUIRE(index.open(QIODevice::WriteOnly | QIODevice::Truncate));
        index.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        index.close();
    }
    {
        PlaylistRepo repo(nullptr, cache_dir);
        repo.load_cache();
        const auto& lists = repo.get_lists();
        REQUIRE(lists.size() == 3);
        CHECK(lists.at(0)->id() == pid_b);
    }

    // 索引文件缺失: 行为与旧版本一致, 正常加载全部列表且不报错;
    // 加载后立即按加载顺序重建索引, 使旧版本用户升级后也能得到索引文件
    QFile::remove(cache_dir + QStringLiteral("/playlists.index"));
    {
        PlaylistRepo repo(nullptr, cache_dir);
        repo.load_cache();
        CHECK(repo.get_lists().size() == 3);
        CHECK(QFile::exists(cache_dir + QStringLiteral("/playlists.index")));
        QFile index(cache_dir + QStringLiteral("/playlists.index"));
        REQUIRE(index.open(QIODevice::ReadOnly));
        const QJsonArray arr = QJsonDocument::fromJson(index.readAll()).array();
        CHECK(arr.size() == 3);
    }

    // 索引内容损坏: 忽略索引, 仍加载全部列表
    {
        QFile index(cache_dir + QStringLiteral("/playlists.index"));
        REQUIRE(index.open(QIODevice::WriteOnly | QIODevice::Truncate));
        index.write("{ not an array");
        index.close();
    }
    {
        PlaylistRepo repo(nullptr, cache_dir);
        repo.load_cache();
        CHECK(repo.get_lists().size() == 3);
    }
}

TEST_CASE("PlaylistRepo: 新建列表默认名重名时追加序号后缀", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_default_name"));
    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId pid_a = repo.create_list();
    const PlaylistId pid_b = repo.create_list();
    const PlaylistId pid_c = repo.create_list();
    REQUIRE(!pid_a.is_null());
    REQUIRE(!pid_b.is_null());
    REQUIRE(!pid_c.is_null());

    // 删除中间列表后新建: 候选默认名已存在, 追加 " (1)" 后缀
    repo.remove_list(pid_b);
    const PlaylistId pid_d = repo.create_list();
    auto playlist_d        = repo.find_playlist_by_id(pid_d);
    REQUIRE(playlist_d != nullptr);
    CHECK(playlist_d->name() == QStringLiteral("New playlist 3 (1)"));

    QSet<QString> names;
    for (const auto& playlist : repo.get_lists()) {
        REQUIRE(playlist != nullptr);
        names.insert(playlist->name());
    }
    CHECK(names.size() == repo.get_lists().size());
}

TEST_CASE("PlaylistRepo: 复制列表重名时追加序号后缀", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_copy_name"));
    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId pid = repo.create_list();
    repo.rename_list(pid, QStringLiteral("Chill"));
    repo.copy_list(pid);
    repo.copy_list(pid);

    QVector<QString> names;
    for (const auto& playlist : repo.get_lists()) {
        REQUIRE(playlist != nullptr);
        names.push_back(playlist->name());
    }
    CHECK(names.size() == 3);
    CHECK(names.contains(QStringLiteral("Chill")));
    CHECK(names.contains(QStringLiteral("Chill (1)")));
    CHECK(names.contains(QStringLiteral("Chill (2)")));
}

TEST_CASE("PlaylistRepo: 缓存原子写入, 残留临时文件不影响加载", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_atomic"));
    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId pid = repo.create_list();
    REQUIRE(!pid.is_null());
    auto pl = repo.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);

    // 写完只剩目标文件(临时文件已被 rename 消耗)
    const QStringList files =
        QDir(cache_dir).entryList(QStringList() << QStringLiteral("*.wcpl"), QDir::Files);
    REQUIRE(files.size() == 1);

    pl->add_track(QStringLiteral("/music/atomic.mp3"));
    repo.save_list_to_cache(pl);

    // 模拟上次在 rename 前崩溃留下的临时文件: 不参与加载, 原列表仍完好
    {
        QFile tmp(cache_dir + QLatin1Char('/') + files.first() + QStringLiteral(".tmp"));
        REQUIRE(tmp.open(QIODevice::WriteOnly));
        tmp.write("{ half written");
    }

    PlaylistRepo reloaded(nullptr, cache_dir);
    reloaded.load_cache();
    REQUIRE(reloaded.get_lists().size() == 1);
    CHECK(reloaded.get_lists().first()->track_count() == 1u);
}

TEST_CASE("PlaylistRepo: 损坏的缓存保留为 .bad, 不影响其余列表", "[playlist][repo]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("repo_corrupt"));
    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId good_pid = repo.create_list();
    REQUIRE(!good_pid.is_null());

    const QString broken_path = cache_dir + QStringLiteral("/broken.wcpl");
    {
        QFile broken(broken_path);
        REQUIRE(broken.open(QIODevice::WriteOnly));
        broken.write("{ truncated \"tracks\": [");
    }

    PlaylistRepo reloaded(nullptr, cache_dir);
    reloaded.load_cache();

    // 完好列表仍能加载; 损坏文件被改名保留, 不再参与后续加载
    CHECK(reloaded.get_lists().size() == 1);
    CHECK(reloaded.get_lists().first()->id() == good_pid);
    CHECK(QFile::exists(broken_path + QStringLiteral(".bad")));
    CHECK(!QFile::exists(broken_path));

    PlaylistRepo again(nullptr, cache_dir);
    again.load_cache();
    CHECK(again.get_lists().size() == 1);
}
