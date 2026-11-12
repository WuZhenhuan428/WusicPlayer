#include "model/library/library.h"
#include "model/library/library_track.h"
#include "support/helpers.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("Library: 内存索引 upsert/查询/缺失/移除", "[library]")
{
    Library lib;
    LibraryTrack t1 = LibraryTrack::from_path(norm("/a/1.mp3"));
    LibraryTrack t2 = LibraryTrack::from_path(norm("/a/2.mp3"));
    lib.upsert(t1);
    lib.upsert(t2);
    CHECK(lib.track_count() == 2);
    CHECK(lib.track_by_path(norm("/a/1.mp3")) != nullptr);
    CHECK(lib.track_by_id(t2.track_id) != nullptr);
    CHECK(lib.track_by_id(TrackId::create_uuid()) == nullptr);
    CHECK(lib.track_by_path(norm("/a/3.mp3")) == nullptr);

    // upsert 同一路径:身份保持,元数据更新
    t1.meta.title = "Updated";
    lib.upsert(t1);
    CHECK(lib.track_count() == 2);
    CHECK(lib.track_by_path(norm("/a/1.mp3"))->meta.title == "Updated");
    CHECK(lib.track_by_id(t1.track_id)->meta.title == "Updated");

    // 缺失标记
    CHECK(lib.mark_missing(norm("/a/1.mp3"), true));
    CHECK(lib.track_by_path(norm("/a/1.mp3"))->missing);
    CHECK(!lib.mark_missing(norm("/a/9.mp3"), true));

    // 移除
    lib.remove_by_path(norm("/a/2.mp3"));
    CHECK(lib.track_count() == 1);
    CHECK(lib.track_by_id(t2.track_id) == nullptr);
}
