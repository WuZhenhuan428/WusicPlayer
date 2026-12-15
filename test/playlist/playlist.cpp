#include "model/playlist/playlist.h"
#include "model/library/library_track.h"
#include "support/helpers.hpp"
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("Track: 身份与路径规范化", "[playlist]")
{
    Playlist pl("identity");
    Track t1 = pl.add_track("relative/dir/foo.mp3"); // 相对路径 → 规范化
    CHECK(!t1.entry_id.is_null());
    CHECK(t1.filepath == utils::path::normalize_path("relative/dir/foo.mp3"));
    CHECK(t1.source == TrackSource::External);
    CHECK(t1.meta.filepath == t1.filepath); // 不变量:meta.filepath 与 filepath 一致
    CHECK(t1.meta.filename == "foo.mp3");
    CHECK(!t1.meta.is_valid); // 未解析标签时无效

    Track t2 = pl.add_track("/abs/path/bar.flac");
    CHECK(!t2.entry_id.is_null());
    CHECK(t2.entry_id != t1.entry_id); // 每首曲目独立身份
    CHECK(pl.track_count() == 2u);

    // from_entry:保留指定身份(反序列化路径)
    EntryId eid = EntryId::create_uuid();
    Track t3    = Track::from_entry(eid, "/abs/path/baz.ogg");
    CHECK(t3.entry_id == eid);
    CHECK(t3.filepath == utils::path::normalize_path("/abs/path/baz.ogg"));
    CHECK(t3.source == TrackSource::External);

    // 库条目字段
    Track t4;
    t4.library_track_id = TrackId::create_uuid();
    t4.source           = TrackSource::Library;
    t4.missing          = true;
    pl.add_track_object(t4);
    CHECK(pl.track_count() == 3u);
    CHECK(t4.entry_id.is_null() == false);
}

TEST_CASE("Playlist: 查找与删除条目", "[playlist]")
{
    Playlist pl("find");
    Track t            = pl.add_track("/abs/path/a.mp3");

    const Track* found = pl.find_track_by_id(t.entry_id);
    CHECK(found != nullptr);
    if (found) {
        CHECK(found->filepath == t.filepath);
    }
    CHECK(pl.find_track_by_id(EntryId()) == nullptr);              // 空身份未命中
    CHECK(pl.find_track_by_id(EntryId::create_uuid()) == nullptr); // 随机身份未命中

    pl.remove_track(t.entry_id);
    CHECK(pl.track_count() == 0u);
    CHECK(pl.find_track_by_id(t.entry_id) == nullptr);
    CHECK(pl.empty());
}

TEST_CASE("Playlist: 批量删除条目保留顺序并重建索引", "[playlist]")
{
    Playlist pl("batch");
    QVector<EntryId> ids;
    for (int i = 0; i < 5; ++i) {
        Track t = pl.add_track(QStringLiteral("/abs/path/%1.mp3").arg(i));
        ids.append(t.entry_id);
    }

    const EntryId unknown = EntryId::create_uuid();
    QVector<EntryId> removed;
    const int count = pl.remove_tracks({ids[1], ids[3], ids[3], EntryId(), unknown}, &removed);
    CHECK(count == 2);
    CHECK(removed.size() == 2);
    CHECK(removed.contains(ids[1]));
    CHECK(removed.contains(ids[3]));
    CHECK(pl.track_count() == 3u);

    const auto& tracks = pl.get_tracks();
    REQUIRE(tracks.size() == 3);
    CHECK(tracks[0].entry_id == ids[0]);
    CHECK(tracks[1].entry_id == ids[2]);
    CHECK(tracks[2].entry_id == ids[4]);

    CHECK(pl.find_track_by_id(ids[2]) != nullptr);
    CHECK(pl.find_track_by_id(ids[1]) == nullptr);
    CHECK(pl.remove_tracks({ids[1]}) == 0); // 已删除条目: 无操作
    CHECK(pl.remove_tracks({}) == 0);
}

TEST_CASE("Playlist: 去除重复曲目保留首次出现并重建索引", "[playlist]")
{
    Playlist pl("duplicates");
    Track a  = pl.add_track("/abs/path/a.mp3");
    Track b  = pl.add_track("/abs/path/b.mp3");
    Track a2 = pl.add_track("/abs/path/a.mp3");
    Track c  = pl.add_track("/abs/path/c.mp3");
    Track b2 = pl.add_track("/abs/path/b.mp3");

    QVector<EntryId> removed;
    CHECK(pl.remove_duplicate_tracks(&removed) == 2);
    CHECK(removed.size() == 2);
    CHECK(removed.contains(a2.entry_id));
    CHECK(removed.contains(b2.entry_id));
    CHECK(pl.track_count() == 3u);

    const auto& tracks = pl.get_tracks();
    REQUIRE(tracks.size() == 3);
    CHECK(tracks[0].entry_id == a.entry_id);
    CHECK(tracks[1].entry_id == b.entry_id);
    CHECK(tracks[2].entry_id == c.entry_id);
    CHECK(pl.find_track_by_id(a.entry_id) != nullptr);
    CHECK(pl.find_track_by_id(c.entry_id) != nullptr);
    CHECK(pl.remove_duplicate_tracks() == 0);
}

TEST_CASE("Playlist: 更新元数据", "[playlist]")
{
    Playlist pl("meta");
    Track t = pl.add_track("/abs/path/a.mp3");

    TrackMetaData meta;
    meta.title    = "Title";
    meta.artist   = "Artist";
    meta.is_valid = true;
    CHECK(pl.update_track_meta(t.entry_id, meta));

    const Track* found = pl.find_track_by_id(t.entry_id);
    CHECK(found != nullptr);
    if (found) {
        CHECK(found->meta.title == "Title");
        CHECK(found->meta.artist == "Artist");
        CHECK(found->meta.filepath == found->filepath); // 不变量
        CHECK(found->meta.filename == "a.mp3");
    }
    CHECK(!pl.update_track_meta(EntryId::create_uuid(), meta)); // 未命中返回 false
}

TEST_CASE("Playlist: 外部条目升级为库引用", "[playlist]")
{
    Playlist pl("upgrade");
    Track ext = pl.add_track("/lib/now_in_lib.mp3");
    CHECK(ext.source == TrackSource::External);

    const TrackId lib_id = TrackId::create_uuid();
    const int upgraded =
        pl.upgrade_external_tracks([&](const QString& path) -> std::shared_ptr<const LibraryTrack> {
            if (path == utils::path::normalize_path("/lib/now_in_lib.mp3")) {
                LibraryTrack lt;
                lt.track_id      = lib_id;
                lt.filepath      = path;
                lt.meta.title    = "In Library";
                lt.meta.is_valid = true;
                return std::make_shared<const LibraryTrack>(std::move(lt));
            }
            return nullptr;
        });
    CHECK(upgraded == 1);
    const Track* t = pl.find_track_by_id(ext.entry_id);
    CHECK(t != nullptr);
    if (t) {
        CHECK(t->source == TrackSource::Library);
        CHECK(t->library_track_id == lib_id);
        CHECK(t->meta.title == "In Library");
    }

    // 路径不在库中 → 不升级
    const int upgraded2 = pl.upgrade_external_tracks(
        [](const QString&) -> std::shared_ptr<const LibraryTrack> { return nullptr; });
    CHECK(upgraded2 == 0);
    CHECK(pl.find_track_by_id(ext.entry_id)->source == TrackSource::Library); // 已升级,保持
}

TEST_CASE("Playlist: 库引用与缺失标记", "[playlist]")
{
    Playlist pl("ref");

    // 库引用条目
    Track lib_track;
    lib_track.source           = TrackSource::Library;
    lib_track.library_track_id = TrackId::create_uuid();
    lib_track.filepath         = "/lib/1.mp3";
    lib_track.meta.title       = "Old";
    lib_track.meta.is_valid    = true;
    pl.add_track_object(lib_track);

    // 外部条目(标记缺失)
    Track ext = pl.add_track("/ext/missing.mp3");
    CHECK(pl.set_track_missing(ext.entry_id, true));
    CHECK(pl.find_track_by_id(ext.entry_id)->missing);

    // refresh_library_tracks:仅刷新库引用条目;解析器返回 nullptr 表示库中已无
    auto resolver = [&](const TrackId& id) -> std::shared_ptr<const LibraryTrack> {
        if (id == lib_track.library_track_id) {
            LibraryTrack lt;
            lt.track_id      = id;
            lt.filepath      = "/lib/1.mp3";
            lt.missing       = true; // 库中标记缺失
            lt.meta.title    = "New";
            lt.meta.is_valid = true;
            return std::make_shared<const LibraryTrack>(std::move(lt));
        }
        return nullptr;
    };
    int updated = pl.refresh_library_tracks(resolver);
    CHECK(updated == 1); // 外部条目不参与刷新
    CHECK(pl.track_count() == 2);
    const Track* t = pl.find_track_by_id(lib_track.entry_id);
    CHECK(t != nullptr);
    if (t) {
        CHECK(t->meta.title == "New");
        CHECK(t->missing); // 库的缺失标记已同步
    }
    CHECK(pl.track_count() == 2);

    // 幂等: 相同库快照再次刷新 → 无真实变化, 必须返回 0
    // (否则库每次扫描都会触发播放列表全量重建 → 视图跳动)
    CHECK(pl.refresh_library_tracks(resolver) == 0);

    // 仅缺失状态翻转时也算变化
    auto resolver_restored = [&](const TrackId& id) -> std::shared_ptr<const LibraryTrack> {
        if (id == lib_track.library_track_id) {
            LibraryTrack lt;
            lt.track_id      = id;
            lt.filepath      = "/lib/1.mp3";
            lt.missing       = false; // 文件恢复
            lt.meta.title    = "New";
            lt.meta.is_valid = true;
            return std::make_shared<const LibraryTrack>(std::move(lt));
        }
        return nullptr;
    };
    CHECK(pl.refresh_library_tracks(resolver_restored) == 1);
    CHECK(!pl.find_track_by_id(lib_track.entry_id)->missing);
    CHECK(pl.refresh_library_tracks(resolver_restored) == 0); // 再次幂等

    // 移除缺失条目(库引用条目 + 外部条目都被移除)
    int removed = pl.remove_missing_tracks();
    CHECK(removed == 2);
    CHECK(pl.track_count() == 0);
    CHECK(pl.empty());
}
