#include "model/playlist/playlist_view_model.h"
#include "model/playlist/playlist.h"
#include "model/playlist/playlist_repo.h"
#include "support/helpers.hpp"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("PlaylistViewModel: 行级移除不重置模型", "[playlist][view_model]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("vm_row_remove"));

    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString pathA = dir.filePath(QStringLiteral("a.mp3"));
    const QString pathB = dir.filePath(QStringLiteral("b.mp3"));
    const QString pathC = dir.filePath(QStringLiteral("c.mp3"));
    for (const QString& p : {pathA, pathB, pathC}) {
        QFile f(p);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
    }

    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId pid = repo.create_list();
    CHECK(!pid.is_null());
    auto pl = repo.find_playlist_by_id(pid);
    CHECK(pl != nullptr);

    // a(G1) / b(G2) / c(G1)
    // 注意: meta.isValid=false 时 layout 会重新解析真实文件(dummy 文件无标签),
    // 因此内联元数据必须标记为有效才会被使用
    Track ta         = Track::from_filepath(pathA);
    ta.meta.album    = QStringLiteral("G1");
    ta.meta.title    = QStringLiteral("A");
    ta.meta.is_valid = true;
    Track tb         = Track::from_filepath(pathB);
    tb.meta.album    = QStringLiteral("G2");
    tb.meta.title    = QStringLiteral("B");
    tb.meta.is_valid = true;
    Track tc         = Track::from_filepath(pathC);
    tc.meta.album    = QStringLiteral("G1");
    tc.meta.title    = QStringLiteral("C");
    tc.meta.is_valid = true;
    pl->add_track_object(ta);
    pl->add_track_object(tb);
    pl->add_track_object(tc);
    CHECK(pl->track_count() == 3u);
    repo.save_list_to_cache(pl);

    const EntryId id_a = ta.entry_id;
    const EntryId id_b = tb.entry_id;
    const EntryId id_c = tc.entry_id;

    PlaylistViewModel vm(&repo);
    vm.set_playlist(pid);
    wait_until([&] { return vm.rowCount(QModelIndex()) == 3; });
    CHECK(vm.rowCount(QModelIndex()) == 3);
    CHECK(vm.playback_queue().size() == 3);

    int resets = 0;
    QVector<int> removed_rows;
    QVector<bool> removed_parent_valid;
    QObject::connect(&vm, &QAbstractItemModel::modelReset, &vm, [&] { ++resets; });
    QObject::connect(&vm, &QAbstractItemModel::rowsRemoved, &vm,
                     [&](const QModelIndex& parent, int first, int last) {
                         removed_parent_valid.append(parent.isValid());
                         removed_rows.append(last - first + 1);
                     });

    // ---- 1) 平铺场景: 行级移除 c ----
    pl->remove_track(id_c);
    repo.save_list_to_cache(pl);
    vm.remove_tracks_by_ids({id_c});

    CHECK(vm.rowCount(QModelIndex()) == 2);
    CHECK(vm.playback_queue().size() == 2);
    CHECK(resets == 0); // 无整表 reset
    CHECK(removed_rows.size() == 1);
    CHECK(removed_rows.at(0) == 1);
    CHECK(removed_parent_valid.size() == 1);
    CHECK(removed_parent_valid.at(0) == false); // 平铺: 父为根

    // ---- 2) 分组场景: 移除组内最后一首 → 空组自动删除 ----
    // 注意: 重建是异步的, 必须等 modelReset 而非仅看行数(平铺态行数同为 2)
    const int resets_before_group = resets;
    vm.set_sort_expression(QStringLiteral("group { album }"));
    wait_until([&] { return resets > resets_before_group; });
    QCoreApplication::processEvents();
    CHECK(vm.rowCount(QModelIndex()) == 2);  // G1 / G2
    CHECK(vm.rowCount(vm.index(0, 0)) == 1); // G1 内剩 a

    pl->remove_track(id_a);
    repo.save_list_to_cache(pl);
    vm.remove_tracks_by_ids({id_a});

    CHECK(vm.rowCount(QModelIndex()) == 1);   // G1 空 → 删除, 只剩 G2
    CHECK(resets == resets_before_group + 1); // 移除过程无 reset
    // 两次移除: 组内曲目(父=组) + 空组(父=根)
    CHECK(removed_rows.size() == 3);
    CHECK(removed_rows.at(1) == 1);
    CHECK(removed_parent_valid.at(1) == true);  // 曲目在组内
    CHECK(removed_parent_valid.at(2) == false); // 空组从根删除
    CHECK(vm.playback_queue().size() == 1);

    const QModelIndex group_idx = vm.index(0, 0);
    CHECK(vm.rowCount(group_idx) == 1);
    const QModelIndex leaf_idx = vm.index(0, 0, group_idx);
    CHECK(vm.track_at(leaf_idx) == id_b);

    // 对外语义 role: 视图不依赖 Node 内部结构
    CHECK(vm.data(group_idx, wusic::kPlaylistIsGroupRole).toBool());
    CHECK(vm.data(group_idx, wusic::kPlaylistEntryIdRole).toString().isEmpty());
    CHECK(!vm.data(group_idx, wusic::kPlaylistMetaRole).isValid());
    CHECK(!vm.data(leaf_idx, wusic::kPlaylistIsGroupRole).toBool());
    CHECK(vm.data(leaf_idx, wusic::kPlaylistEntryIdRole).toString() ==
          id_b.to_string_without_brace());
    CHECK(vm.data(leaf_idx, wusic::kPlaylistMetaRole).value<TrackMetaData>().title ==
          QStringLiteral("B"));

    // ---- 3) 不存在的条目: 无副作用 ----
    vm.remove_tracks_by_ids({EntryId::create_uuid()});
    CHECK(vm.rowCount(QModelIndex()) == 1);
    CHECK(removed_rows.size() == 3);

    QCoreApplication::processEvents();
}

TEST_CASE("PlaylistViewModel: 表头列编辑", "[playlist][view_model]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("vm_column_edit"));

    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("a.mp3"));
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("x");
    f.close();

    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId pid = repo.create_list();
    auto pl              = repo.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);

    Track t         = Track::from_filepath(path);
    t.meta.title    = QStringLiteral("A");
    t.meta.album    = QStringLiteral("Album");
    t.meta.is_valid = true;
    pl->add_track_object(t);
    repo.save_list_to_cache(pl);

    PlaylistViewModel vm(&repo);
    vm.set_playlist(pid);
    wait_until([&] { return vm.rowCount(QModelIndex()) == 1; });
    REQUIRE(vm.rowCount(QModelIndex()) == 1);

    // 第 0 列是"正在播放"标识列, 固定不可删/不可插入到其之前
    CHECK(vm.pinned_column_count() == 1);
    const auto before = vm.get_columns();
    CHECK(before.at(0).sort_type == SortType::NotSorted);
    vm.remove_column(0);
    CHECK(vm.get_columns().size() == before.size());

    // 插入的列必须真的带数据(不能因字段解析失败而显示空白)
    const int duration_idx = static_cast<int>(vm.get_columns().size());
    vm.insert_column(duration_idx, TableColumn{QStringLiteral("Len"), SortType::Duration});
    CHECK(vm.columnCount() == duration_idx + 1);
    CHECK(vm.headerData(duration_idx, Qt::Horizontal, Qt::DisplayRole).toString() == "Len");
    const QString duration_text = vm.data(vm.index(0, duration_idx), Qt::DisplayRole).toString();
    CHECK(duration_text.contains(':'));

    vm.insert_column(1, TableColumn{QStringLiteral("Name"), SortType::Title});
    CHECK(vm.data(vm.index(0, 1), Qt::DisplayRole).toString() == QStringLiteral("A"));

    // 重命名列刷新表头
    vm.rename_column(1, QStringLiteral("Renamed"));
    CHECK(vm.headerData(1, Qt::Horizontal, Qt::DisplayRole).toString() == "Renamed");

    QCoreApplication::processEvents();
}

TEST_CASE("PlaylistViewModel: 元数据刷新分档", "[playlist][view_model]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("vm_meta_tier"));

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString pathA = dir.filePath(QStringLiteral("a.mp3"));
    const QString pathB = dir.filePath(QStringLiteral("b.mp3"));
    for (const QString& p : {pathA, pathB}) {
        QFile f(p);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
    }

    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId pid = repo.create_list();
    auto pl              = repo.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);

    Track ta         = Track::from_filepath(pathA);
    ta.meta.title    = QStringLiteral("A");
    ta.meta.artist   = QStringLiteral("Artist 1");
    ta.meta.is_valid = true;
    Track tb         = Track::from_filepath(pathB);
    tb.meta.title    = QStringLiteral("B");
    tb.meta.artist   = QStringLiteral("Artist 2");
    tb.meta.is_valid = true;
    pl->add_track_object(ta);
    pl->add_track_object(tb);
    repo.save_list_to_cache(pl);

    PlaylistViewModel vm(&repo);
    vm.set_playlist(pid);
    wait_until([&] { return vm.rowCount(QModelIndex()) == 2; });
    REQUIRE(vm.rowCount(QModelIndex()) == 2);

    int resets       = 0;
    int data_changed = 0;
    QObject::connect(&vm, &QAbstractItemModel::modelReset, &vm, [&] { ++resets; });
    QObject::connect(
        &vm, &QAbstractItemModel::dataChanged, &vm,
        [&](const QModelIndex&, const QModelIndex&, const QList<int>&) { ++data_changed; });

    // ---- 1) 只改歌词(既不显示也不参与布局) → 不动视图 ----
    vm.on_meta_updated({ta.entry_id}, QSet<QString>{QStringLiteral("lyrics")});
    QCoreApplication::processEvents();
    CHECK(resets == 0);
    CHECK(data_changed == 0);

    // ---- 2) 改显示列(artist) → 只有 dataChanged, 不重建 ----
    vm.on_meta_updated({ta.entry_id}, QSet<QString>{QStringLiteral("artist")});
    QCoreApplication::processEvents();
    CHECK(resets == 0);
    CHECK(data_changed >= 1);

    // ---- 3) 改布局依赖字段(分组键) → 恰好一次重建 ----
    vm.set_sort_expression(QStringLiteral("group { artist }"));
    wait_until([&] { return resets >= 1; });
    REQUIRE(resets >= 1);
    const int resets_before = resets;
    data_changed            = 0;

    vm.on_meta_updated({ta.entry_id}, QSet<QString>{QStringLiteral("artist")});
    wait_until([&] { return resets > resets_before; });
    CHECK(resets == resets_before + 1);

    // 只改歌词在分组状态下同样不动视图
    data_changed = 0;
    vm.on_meta_updated({ta.entry_id}, QSet<QString>{QStringLiteral("lyrics")});
    QCoreApplication::processEvents();
    CHECK(resets == resets_before + 1);
    CHECK(data_changed == 0);

    QCoreApplication::processEvents();
}

TEST_CASE("PlaylistViewModel: 多级分组下定位当前曲目并定点刷新", "[playlist][view_model]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("vm_multi_group"));
    const QString audio_dir = temp_path(QStringLiteral("vm_multi_group_audio"));
    const QString pathA     = make_audio_file(audio_dir, QStringLiteral("a.mp3"));
    const QString pathB     = make_audio_file(audio_dir, QStringLiteral("b.mp3"));

    PlaylistRepo repo(nullptr, cache_dir);
    const PlaylistId pid = repo.create_list();
    auto pl              = repo.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);

    Track ta         = Track::from_filepath(pathA);
    ta.meta.title    = QStringLiteral("A");
    ta.meta.artist   = QStringLiteral("Artist 1");
    ta.meta.album    = QStringLiteral("Album 1");
    ta.meta.is_valid = true;
    Track tb         = Track::from_filepath(pathB);
    tb.meta.title    = QStringLiteral("B");
    tb.meta.artist   = QStringLiteral("Artist 1");
    tb.meta.album    = QStringLiteral("Album 2");
    tb.meta.is_valid = true;
    pl->add_track_object(ta);
    pl->add_track_object(tb);
    repo.save_list_to_cache(pl);

    PlaylistViewModel vm(&repo);
    vm.set_sort_expression(QStringLiteral("group {\n  artist asc\n  album asc\n}"));
    vm.set_playlist(pid);

    // 根 → 1 个艺术家组 → 2 个专辑组 → 各 1 首曲目
    wait_until([&] {
        if (vm.rowCount(QModelIndex()) != 1) {
            return false;
        }
        const QModelIndex artist_group = vm.index(0, 0);
        return vm.rowCount(artist_group) == 2 && vm.rowCount(vm.index(0, 0, artist_group)) == 1;
    });
    REQUIRE(vm.rowCount(QModelIndex()) == 1);
    const QModelIndex artist_group = vm.index(0, 0);
    REQUIRE(vm.rowCount(artist_group) == 2);

    vm.set_active_track(ta.entry_id);
    const QModelIndex active = vm.get_current_track_index();
    REQUIRE(active.isValid());
    CHECK(vm.track_at(active) == ta.entry_id);
    CHECK(active.parent().isValid());          // 专辑组
    CHECK(active.parent().parent().isValid()); // 艺术家组(第二级)

    int resets       = 0;
    int data_changed = 0;
    QObject::connect(&vm, &QAbstractItemModel::modelReset, &vm, [&] { ++resets; });
    QObject::connect(
        &vm, &QAbstractItemModel::dataChanged, &vm,
        [&](const QModelIndex&, const QModelIndex&, const QList<int>&) { ++data_changed; });

    // 改仅显示列(title): 不重建, 且能定位到多级分组下的该行
    vm.on_meta_updated({ta.entry_id}, QSet<QString>{QStringLiteral("title")});
    QCoreApplication::processEvents();
    CHECK(resets == 0);
    CHECK(data_changed >= 1);

    QCoreApplication::processEvents();
}
