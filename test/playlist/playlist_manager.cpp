#include "model/playlist/playlist_manager.h"
#include "model/library/library_manager.h"
#include "model/library/library_track.h"
#include "support/library_helpers.hpp"
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("PlaylistManager: 单文件添加策略", "[playlist]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }

    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("single_file_policy")));
    LibraryManager lib;
    CHECK(lib.initialize(data_dir.filePath("lib.db")));
    pm.set_library_manager(&lib);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(playlists.size() == 1);
    if (playlists.isEmpty()) {
        return;
    }
    const PlaylistId pid = playlists.first()->id();

    // keep_external:未命中 → 外部条目,不注册父目录
    const QString f1     = music_dir.path() + "/external song.mp3";
    make_audio_file(music_dir.path(), "external song.mp3");
    pm.add_track(pid, f1, AddFilePolicy::KeepExternal);
    CHECK(lib.watched_folders().isEmpty());
    auto tracks = playlists.first()->get_tracks();
    CHECK(tracks.size() == 1);
    CHECK(tracks[0].source == TrackSource::External);
    CHECK(tracks[0].filepath == norm(f1));

    // import_to_library:未命中 → 注册父目录(库扫描完成后 upgrade 为库引用)
    const QString f2 = music_dir.path() + "/sub/imported.mp3";
    make_audio_file(music_dir.path() + "/sub", "imported.mp3");
    pm.add_track(pid, f2, AddFilePolicy::ImportToLibrary);
    CHECK(lib.watched_folders().contains(norm(music_dir.path() + "/sub")));
    tracks = playlists.first()->get_tracks();
    CHECK(tracks.size() == 2);
    CHECK(tracks[1].source == TrackSource::External); // 扫描未完成 → 仍为外部条目

    // by_operation(全局默认 by_operation):单文件 → 仅外部,不注册
    const QString f3 = music_dir.path() + "/plain.mp3";
    make_audio_file(music_dir.path(), "plain.mp3");
    pm.add_track(pid, f3, AddFilePolicy::ByOperation);
    CHECK(lib.watched_folders().size() == 1); // 只有 sub
    tracks = playlists.first()->get_tracks();
    CHECK(tracks.size() == 3);
    CHECK(tracks[2].source == TrackSource::External);
}

TEST_CASE("PlaylistManager: 全局策略与目录添加", "[playlist]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }

    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("global_policy_folder")));
    LibraryManager lib;
    CHECK(lib.initialize(data_dir.filePath("lib.db")));
    pm.set_library_manager(&lib);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(playlists.size() == 1);
    if (playlists.isEmpty()) {
        return;
    }
    const PlaylistId pid = playlists.first()->id();

    // 全局策略 import_to_library:单文件 by_operation 也注册父目录
    pm.set_add_file_policy(AddFilePolicy::ImportToLibrary);
    CHECK(pm.add_file_policy() == AddFilePolicy::ImportToLibrary);
    make_audio_file(music_dir.path(), "a.mp3");
    pm.add_track(pid, music_dir.path() + "/a.mp3", AddFilePolicy::ByOperation);
    CHECK(lib.watched_folders().contains(norm(music_dir.path())));

    // add_folder keep_external:不注册目录,文件作为外部条目
    make_audio_file(music_dir.path() + "/dir2", "b.mp3");
    pm.add_folder(pid, music_dir.path() + "/dir2", AddFilePolicy::KeepExternal);
    CHECK(!lib.watched_folders().contains(norm(music_dir.path() + "/dir2")));
    auto tracks = playlists.first()->get_tracks();
    CHECK(tracks.size() == 2);
    CHECK(tracks[1].source == TrackSource::External);

    // add_folder import_to_library:注册目录
    make_audio_file(music_dir.path() + "/dir3", "c.mp3");
    pm.add_folder(pid, music_dir.path() + "/dir3", AddFilePolicy::ImportToLibrary);
    CHECK(lib.watched_folders().contains(norm(music_dir.path() + "/dir3")));
    tracks = playlists.first()->get_tracks();
    CHECK(tracks.size() == 3);
}

TEST_CASE("PlaylistManager: 库内曲目策略", "[playlist]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    make_audio_file(music_dir.path(), "in lib.mp3");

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
    CHECK(lib.track_count() == 1);

    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("library_track_policy")));
    pm.set_library_manager(&lib);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(playlists.size() == 1);
    if (playlists.isEmpty()) {
        return;
    }
    const PlaylistId pid = playlists.first()->id();

    // keep_external 下命中库 → 仍为库引用
    pm.add_track(pid, music_dir.path() + "/in lib.mp3", AddFilePolicy::KeepExternal);
    auto tracks = playlists.first()->get_tracks();
    CHECK(tracks.size() == 1);
    CHECK(tracks[0].source == TrackSource::Library);
    CHECK(!tracks[0].library_track_id.is_null());
    CHECK(tracks[0].filepath == norm(music_dir.path() + "/in lib.mp3"));
}

TEST_CASE("PlaylistManager: 通过库解析曲目", "[playlist]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    make_audio_file(music_dir.path(), "r1.mp3");
    make_audio_file(music_dir.path(), "r2.flac");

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

    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("resolve_track")));
    pm.set_library_manager(&lib);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(playlists.size() == 1);
    const PlaylistId pid = playlists.last()->id();

    // 库内文件 → 库引用条目(元数据走库缓存)
    const QString f1     = music_dir.path() + "/r1.mp3";
    pm.add_track(pid, f1);
    auto tracks = playlists.last()->get_tracks();
    CHECK(tracks.size() == 1);
    CHECK(tracks[0].source == TrackSource::Library);
    CHECK(!tracks[0].library_track_id.is_null());
    CHECK(tracks[0].filepath == norm(f1));
    CHECK(tracks[0].meta.title == "r1.mp3"); // 假文件回退文件名

    // 库外文件 → 外部条目(不强制入库)
    const QString f3 = make_audio_file(music_dir.path(), "external.mp3");
    pm.add_track(pid, f3);
    tracks = playlists.last()->get_tracks();
    CHECK(tracks.size() == 2);
    CHECK(tracks[1].source == TrackSource::External);
    CHECK(tracks[1].library_track_id.is_null());
}

TEST_CASE("PlaylistManager: 库条目路径变化跟随", "[playlist]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    const QString oldp = make_audio_file(music_dir.path(), "p.mp3");
    const QString newp = music_dir.path() + "/renamed.mp3";

    LibraryManager lib;
    CHECK(lib.initialize(data_dir.filePath("lib.db")));
    CHECK(scan_and_wait(lib, [&]() { lib.add_watched_folder(music_dir.path()); }));

    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("library_path_follow")));
    pm.set_library_manager(&lib);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(!playlists.isEmpty());
    if (playlists.isEmpty()) {
        return;
    }
    const PlaylistId pid = playlists.last()->id();
    pm.add_track(pid, oldp);
    auto tracks = playlists.last()->get_tracks();
    CHECK(tracks.size() == 1);
    CHECK(tracks[0].source == TrackSource::Library);
    CHECK(tracks[0].filepath == norm(oldp));
    const TrackId id = tracks[0].library_track_id;

    CHECK(QFile::rename(oldp, newp));
    CHECK(scan_and_wait(lib, [&]() { lib.start_scan(); }));

    tracks = playlists.last()->get_tracks();
    CHECK(tracks.size() == 1);
    CHECK(tracks[0].library_track_id == id);
    CHECK(tracks[0].filepath == norm(newp)); // 条目路径跟随库条目迁移
    CHECK(!tracks[0].missing);
    CHECK(QFileInfo::exists(tracks[0].filepath));
}

TEST_CASE("PlaylistManager: add_folder 同步入库", "[playlist]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_dir;
    CHECK(data_dir.isValid());
    CHECK(music_dir.isValid());
    if (!data_dir.isValid() || !music_dir.isValid()) {
        return;
    }
    make_audio_file(music_dir.path(), "f1.mp3");
    make_audio_file(music_dir.path(), "f2.flac");

    LibraryManager lib;
    QEventLoop loop;
    bool lib_scanned = false;
    QObject::connect(&lib, &LibraryManager::sgn_scan_finished, &loop, [&]() {
        lib_scanned = true;
        loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit); // 超时保护
    CHECK(lib.initialize(data_dir.filePath("lib.db")));

    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("add_folder_import")));
    pm.set_library_manager(&lib);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(playlists.size() == 1);
    const PlaylistId pid = playlists.last()->id();

    // add_folder 应同时把目录加入库监控并触发扫描
    pm.add_folder(pid, music_dir.path());
    loop.exec();
    CHECK(lib_scanned);
    CHECK(lib.track_count() == 2); // 库被填充 → 搜索可用

    // 库扫描完成后,播放列表外部条目升级为库引用
    const auto& tracks = playlists.last()->get_tracks();
    CHECK(tracks.size() == 2);
    for (const auto& t : tracks) {
        CHECK(t.source == TrackSource::Library);
        CHECK(!t.library_track_id.is_null());
    }
}

TEST_CASE("PlaylistManager: 上一首/下一首身份", "[playlist]")
{
    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("next_prev")));
    pm.create_playlist();
    auto pls = pm.get_playlists();
    CHECK(pls.size() == 1);
    if (pls.isEmpty()) {
        return;
    }
    const PlaylistId pid = pls.first()->id();
    pm.switch_to_playlist(pid);
    pm.add_track(pid, "/mnt/next/1.mp3");
    pm.add_track(pid, "/mnt/next/2.mp3");
    pm.get_view_model()->rebuild(); // 同步构建播放队列

    const auto& tracks = pls.first()->get_tracks();
    CHECK(tracks.size() == 2);
    pm.set_current_track(tracks[0].entry_id);

    // in_order:第一首 → 第二首
    const EntryId next = pm.next_track(PlayMode::InOrder);
    CHECK(next == tracks[1].entry_id);

    // 第二首 → 第一首
    const EntryId prev = pm.prev_track(PlayMode::InOrder);
    CHECK(prev == tracks[0].entry_id);

    // 首部不回绕:返回空
    const EntryId none = pm.prev_track(PlayMode::InOrder);
    CHECK(none.is_null());

    // 当前项已被更新(m_context 副作用)
    CHECK(pm.get_current_track_id() == tracks[0].entry_id);
}

TEST_CASE("PlaylistManager: 移除最后一个列表", "[playlist]")
{
    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("remove_last")));
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    CHECK(playlists.size() == 1);
    const PlaylistId pid = playlists.last()->id();
    pm.switch_to_playlist(pid);

    pm.remove_playlist(pid); // 删除最后一个列表,不应崩溃
    CHECK(pm.get_playlists().isEmpty());
    CHECK(pm.get_current_playlist_id().is_null());
    CHECK(pm.get_current_playlist_name().isEmpty()); // 空列表名
    CHECK(pm.get_playlist_by_id(pid).isEmpty());     // 不存在的列表
    CHECK(pm.get_current_track().isEmpty());
    CHECK(!pm.get_current_metadata().is_valid); // 空元数据
}

TEST_CASE("PlaylistManager: 批量删除 1000 条只删除/通知一次且行级更新", "[playlist]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("bulk_remove"));
    PlaylistManager pm(nullptr, cache_dir);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 1);
    const PlaylistId pid   = playlists.first()->id();

    constexpr int k_total  = 1200;
    constexpr int k_remove = 1000;
    const auto& pl         = playlists.first();
    QVector<EntryId> ids;
    ids.reserve(k_total);
    for (int i = 0; i < k_total; ++i) {
        Track t         = Track::from_filepath(QStringLiteral("/music/bulk/%1.mp3").arg(i));
        t.meta.title    = QStringLiteral("Track %1").arg(i);
        t.meta.artist   = QStringLiteral("Artist");
        t.meta.album    = QStringLiteral("Album");
        t.meta.is_valid = true;
        pl->add_track_object(t);
        ids.append(t.entry_id);
    }
    pm.persist(pid);

    auto* vm = pm.get_view_model();
    REQUIRE(vm != nullptr);
    pm.switch_to_playlist(pid);
    REQUIRE(wait_until([&] { return vm->rowCount(QModelIndex()) == k_total; }));
    QCoreApplication::processEvents();

    int content_changed = 0;
    int set_changed     = 0;
    int resets          = 0;
    QObject::connect(&pm, &PlaylistManager::sgn_playlist_content_changed, &pm,
                     [&](const PlaylistId& changed_pid) {
                         if (changed_pid == pid) {
                             ++content_changed;
                         }
                     });
    QObject::connect(&pm, &PlaylistManager::sgn_playlist_set_changed, &pm, [&] { ++set_changed; });
    QObject::connect(vm, &QAbstractItemModel::modelReset, vm, [&] { ++resets; });

    CHECK(pm.remove_tracks(pid, ids.mid(0, k_remove)) == k_remove);
    CHECK(content_changed == 1);
    CHECK(set_changed == 0);
    CHECK(resets == 0);
    CHECK(pl->track_count() == static_cast<size_t>(k_total - k_remove));
    CHECK(vm->rowCount(QModelIndex()) == k_total - k_remove);
    CHECK(pl->find_track_by_id(ids.first()) == nullptr);
    CHECK(pl->find_track_by_id(ids.at(k_remove)) != nullptr);

    // 重新从缓存加载, 确认删除结果确实只删除一次后的最终状态
    PlaylistRepo reloaded_repo(nullptr, cache_dir);
    reloaded_repo.load_cache();
    auto reloaded = reloaded_repo.find_playlist_by_id(pid);
    REQUIRE(reloaded != nullptr);
    CHECK(reloaded->track_count() == static_cast<size_t>(k_total - k_remove));
}

TEST_CASE("PlaylistManager: 列表改名与非当前列表内容变化不重建当前歌曲表", "[playlist]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("signal_split_view"));
    PlaylistManager pm(nullptr, cache_dir);
    pm.create_playlist();
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 2);
    const PlaylistId pid_a = playlists.at(0)->id();
    const PlaylistId pid_b = playlists.at(1)->id();

    auto make_track        = [](int i) {
        Track t         = Track::from_filepath(QStringLiteral("/music/signal/%1.mp3").arg(i));
        t.meta.title    = QStringLiteral("Track %1").arg(i);
        t.meta.album    = QStringLiteral("Album");
        t.meta.is_valid = true;
        return t;
    };
    playlists.at(0)->add_track_object(make_track(0));
    playlists.at(0)->add_track_object(make_track(1));
    playlists.at(1)->add_track_object(make_track(2));

    auto* vm = pm.get_view_model();
    REQUIRE(vm != nullptr);
    pm.switch_to_playlist(pid_a);
    REQUIRE(wait_until([&] { return vm->rowCount(QModelIndex()) == 2; }));
    QCoreApplication::processEvents();

    int set_changed     = 0;
    int content_changed = 0;
    int resets          = 0;
    QObject::connect(&pm, &PlaylistManager::sgn_playlist_set_changed, &pm, [&] { ++set_changed; });
    QObject::connect(&pm, &PlaylistManager::sgn_playlist_content_changed, &pm,
                     [&](const PlaylistId&) { ++content_changed; });
    QObject::connect(vm, &QAbstractItemModel::modelReset, vm, [&] { ++resets; });

    // 列表集合变化(改名 B)只通知集合变化, 不重建当前列表 A 的视图
    pm.rename_playlist(pid_b, QStringLiteral("B renamed"));
    CHECK(set_changed == 1);
    CHECK(content_changed == 0);
    CHECK(resets == 0);

    // 非当前列表 B 的内容变化只通知 B, A 的视图保持不重建
    pm.find_playlist_by_id(pid_b)->add_track_object(make_track(3));
    pm.persist(pid_b);
    CHECK(set_changed == 1);
    CHECK(content_changed == 1);
    CHECK(resets == 0);

    // 当前列表 A 的内容变化 → 重建 A 的视图
    pm.find_playlist_by_id(pid_a)->add_track_object(make_track(4));
    pm.persist(pid_a);
    CHECK(content_changed == 2);
    REQUIRE(wait_until([&] { return resets > 0; }));
    CHECK(wait_until([&] { return vm->rowCount(QModelIndex()) == 3; }));
}

TEST_CASE("PlaylistManager: 按指定列表删除条目不影响当前列表", "[playlist]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("remove_from_other"));
    PlaylistManager pm(nullptr, cache_dir);
    pm.create_playlist();
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 2);
    const PlaylistId pid_a = playlists.at(0)->id();
    const PlaylistId pid_b = playlists.at(1)->id();

    Track a1               = playlists.at(0)->add_track(QStringLiteral("/music/a1.mp3"));
    Track a2               = playlists.at(0)->add_track(QStringLiteral("/music/a2.mp3"));
    Track b1               = playlists.at(1)->add_track(QStringLiteral("/music/b1.mp3"));
    Track b2               = Track::from_filepath(QStringLiteral("/music/b2.mp3"));
    b2.missing             = true;
    playlists.at(1)->add_track_object(b2);
    pm.persist(pid_a);
    pm.persist(pid_b);

    auto* vm = pm.get_view_model();
    REQUIRE(vm != nullptr);
    pm.switch_to_playlist(pid_a);
    pm.set_current_track(a1.entry_id);
    REQUIRE(wait_until([&] { return vm->rowCount(QModelIndex()) == 2; }));
    QCoreApplication::processEvents();

    int resets = 0;
    QObject::connect(vm, &QAbstractItemModel::modelReset, vm, [&] { ++resets; });

    // 删除非当前列表 B 的条目: B 变化, A 与视图不变
    CHECK(pm.remove_track(pid_b, b1.entry_id));
    CHECK(!pm.remove_track(pid_b, b1.entry_id)); // 已删除: 无操作
    CHECK(playlists.at(1)->track_count() == 1u);
    CHECK(playlists.at(1)->find_track_by_id(b1.entry_id) == nullptr);
    CHECK(playlists.at(0)->track_count() == 2u);
    CHECK(playlists.at(0)->find_track_by_id(a1.entry_id) != nullptr);
    CHECK(pm.get_current_playlist_id() == pid_a);
    CHECK(pm.get_current_track_id() == a1.entry_id);
    CHECK(vm->rowCount(QModelIndex()) == 2);
    CHECK(resets == 0);

    // 清理非当前列表 B 的缺失条目: 只影响 B
    CHECK(pm.remove_missing_tracks(pid_b) == 1);
    CHECK(playlists.at(1)->track_count() == 0u);
    CHECK(playlists.at(0)->track_count() == 2u);
    CHECK(pm.get_current_playlist_id() == pid_a);
    CHECK(pm.get_current_track_id() == a1.entry_id);
    CHECK(vm->rowCount(QModelIndex()) == 2);
    CHECK(resets == 0);

    // 当前列表 A 仍可按显式 pid 删除, 且当前曲目被清空
    CHECK(pm.remove_track(pid_a, a1.entry_id));
    CHECK(playlists.at(0)->track_count() == 1u);
    CHECK(pm.get_current_track_id().is_null());
    CHECK(vm->rowCount(QModelIndex()) == 1);
    CHECK(resets == 0);
    CHECK(playlists.at(0)->find_track_by_id(a2.entry_id) != nullptr);
}

TEST_CASE("PlaylistManager: 去除重复条目保留首次出现并同步缓存/视图/上下文", "[playlist]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("remove_duplicates"));
    PlaylistManager pm(nullptr, cache_dir);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 1);
    const PlaylistId pid = playlists.first()->id();
    auto pl              = pm.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);

    const Track a  = pl->add_track(QStringLiteral("/music/a.mp3"));
    const Track b  = pl->add_track(QStringLiteral("/music/b.mp3"));
    const Track a2 = pl->add_track(QStringLiteral("/music/a.mp3"));
    pm.persist(pid);

    auto* vm = pm.get_view_model();
    REQUIRE(vm != nullptr);
    pm.switch_to_playlist(pid);
    REQUIRE(wait_until([&] { return vm->rowCount(QModelIndex()) == 3; }));
    pm.set_current_track(a2.entry_id);
    REQUIRE(pm.get_current_track_id() == a2.entry_id);

    int content_changed = 0;
    QObject::connect(&pm, &PlaylistManager::sgn_playlist_content_changed, &pm,
                     [&](const PlaylistId& changed_pid) {
                         if (changed_pid == pid) {
                             ++content_changed;
                         }
                     });

    CHECK(pm.remove_duplicate_tracks(pid) == 1);
    CHECK(pl->track_count() == 2u);
    REQUIRE(pl->get_tracks().size() == 2);
    CHECK(pl->get_tracks().at(0).entry_id == a.entry_id);
    CHECK(pl->get_tracks().at(1).entry_id == b.entry_id);
    CHECK(pm.get_current_track_id().is_null());
    CHECK(content_changed == 1);
    REQUIRE(wait_until([&] { return vm->rowCount(QModelIndex()) == 2; }));

    PlaylistRepo reloaded(nullptr, cache_dir);
    reloaded.load_cache();
    auto reloaded_pl = reloaded.find_playlist_by_id(pid);
    REQUIRE(reloaded_pl != nullptr);
    CHECK(reloaded_pl->track_count() == 2u);
    CHECK(pm.remove_duplicate_tracks(pid) == 0);
}

TEST_CASE("PlaylistManager: apply_meta_update 更新所有列表并写入缓存", "[playlist]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("apply_meta_update"));
    PlaylistManager pm(nullptr, cache_dir);
    pm.create_playlist();
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 2);
    const PlaylistId pid_a  = playlists.at(0)->id();
    const PlaylistId pid_b  = playlists.at(1)->id();

    const QString raw_path  = QStringLiteral("/music/meta/1.mp3");
    const QString norm_path = norm(raw_path);
    Track ta                = Track::from_filepath(raw_path);
    ta.meta.title           = QStringLiteral("Old");
    ta.meta.is_valid        = true;
    Track tb                = ta;
    tb.entry_id             = EntryId::create_uuid();
    auto pl_a               = pm.find_playlist_by_id(pid_a);
    auto pl_b               = pm.find_playlist_by_id(pid_b);
    REQUIRE(pl_a != nullptr);
    REQUIRE(pl_b != nullptr);
    pl_a->add_track_object(ta);
    pl_b->add_track_object(tb);

    auto* vm = pm.get_view_model();
    REQUIRE(vm != nullptr);
    pm.switch_to_playlist(pid_a);
    REQUIRE(wait_until([&] { return vm->rowCount(QModelIndex()) == 1; }));
    QCoreApplication::processEvents();

    TrackMetaData refreshed = Track::from_filepath(raw_path).meta;
    refreshed.title         = QStringLiteral("New");
    refreshed.is_valid      = true;
    pm.apply_meta_update(norm_path, refreshed, QSet<QString>{QStringLiteral("title")});

    CHECK(pl_a->find_track_by_id(ta.entry_id)->meta.title == QStringLiteral("New"));
    CHECK(pl_b->find_track_by_id(tb.entry_id)->meta.title == QStringLiteral("New"));

    PlaylistRepo reloaded_repo(nullptr, cache_dir);
    reloaded_repo.load_cache();
    auto reloaded_a = reloaded_repo.find_playlist_by_id(pid_a);
    auto reloaded_b = reloaded_repo.find_playlist_by_id(pid_b);
    REQUIRE(reloaded_a != nullptr);
    REQUIRE(reloaded_b != nullptr);
    CHECK(reloaded_a->find_track_by_id(ta.entry_id)->meta.title == QStringLiteral("New"));
    CHECK(reloaded_b->find_track_by_id(tb.entry_id)->meta.title == QStringLiteral("New"));
}

TEST_CASE("PlaylistManager: 保存不存在的列表不崩溃", "[playlist]")
{
    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("save_missing")));
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 1);
    const PlaylistId pid = playlists.last()->id();
    playlists.last()->add_track(QStringLiteral("/music/keep.mp3"));

    pm.remove_playlist(pid);
    REQUIRE(pm.get_playlists().isEmpty());

    const QString out_dir  = temp_path(QStringLiteral("save_missing_out"));
    const QString out_path = out_dir + QStringLiteral("/saved.wcpl");
    pm.save_playlist(pid, out_path); // 列表已删除: 不得崩溃, 也不产生文件
    CHECK(!QFile::exists(out_path));
}
