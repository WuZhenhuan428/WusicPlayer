#include "controller/playlist_controller.h"
#include "controller/playlist_interaction.h"
#include "model/playlist/playlist_manager.h"
#include "support/helpers.hpp"

#include <QFile>
#include <QStringList>

#include <catch2/catch_test_macros.hpp>

using namespace test_support;

namespace
{
class FakeInteraction final : public PlaylistInteraction
{
public:
    bool confirm_result = true;
    QStringList open_files;
    QString open_file;
    QString save_file;
    std::optional<QString> text;
    std::optional<AddFilePolicy> policy;
    int confirm_calls = 0;

    [[nodiscard]] bool confirm(const QString&, const QString&) override
    {
        ++confirm_calls;
        return confirm_result;
    }
    void warn(const QString&, const QString&) override {}
    [[nodiscard]] QStringList pick_open_files(const QString&, const QString&) override
    {
        return open_files;
    }
    [[nodiscard]] QString pick_open_file(const QString&, const QString&) override
    {
        return open_file;
    }
    [[nodiscard]] QString pick_directory(const QString&) override
    {
        return {};
    }
    [[nodiscard]] QString pick_save_file(const QString&, const QString&) override
    {
        return save_file;
    }
    [[nodiscard]] std::optional<QString> ask_text(const QString&, const QString&,
                                                  const QString&) override
    {
        return text;
    }
    [[nodiscard]] std::optional<AddFilePolicy> ask_add_policy(const QString&,
                                                              const QString&) override
    {
        return policy;
    }
};
} // namespace

TEST_CASE("PlaylistController: 通过注入交互策略驱动导入/改名/删除", "[playlist][controller]")
{
    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("controller_interaction")));
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 1);
    const PlaylistId pid = playlists.first()->id();

    const QString dir    = temp_path(QStringLiteral("controller_import_files"));
    const QString f1     = make_audio_file(dir, QStringLiteral("a.mp3"));
    const QString f2     = make_audio_file(dir, QStringLiteral("b.flac"));

    FakeInteraction ui;
    PlaylistController pc(&pm, nullptr, nullptr);
    pc.set_interaction(&ui);

    // 导入文件: 文件选择由交互策略提供
    ui.open_files = {f1, f2};
    pc.import_files(pid);
    auto pl = pm.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);
    CHECK(pl->track_count() == 2u);

    // 交互改名: 返回文本时改名; 取消(nullopt)不改
    ui.text = QStringLiteral("Renamed");
    pc.rename_playlist(pid);
    CHECK(pm.get_playlist_by_id(pid) == QStringLiteral("Renamed"));
    ui.text = std::nullopt;
    pc.rename_playlist(pid);
    CHECK(pm.get_playlist_by_id(pid) == QStringLiteral("Renamed"));

    // 删除确认: 拒绝时保留, 同意时删除
    ui.confirm_result = false;
    pc.remove_playlist(pid);
    CHECK(pm.find_playlist_by_id(pid) != nullptr);
    ui.confirm_result = true;
    pc.remove_playlist(pid);
    CHECK(pm.find_playlist_by_id(pid) == nullptr);
}

TEST_CASE("PlaylistController: 加载播放列表不隐式修改分组规则", "[playlist][controller]")
{
    const QString cache_dir = playlist_cache_dir(QStringLiteral("controller_load"));
    PlaylistManager pm(nullptr, cache_dir);
    pm.create_playlist();
    auto playlists = pm.get_playlists();
    REQUIRE(playlists.size() == 1);
    const PlaylistId pid = playlists.first()->id();

    const QString dir    = temp_path(QStringLiteral("controller_load_files"));
    pm.add_track(pid, make_audio_file(dir, QStringLiteral("song.mp3")));

    const QString out_path =
        temp_path(QStringLiteral("controller_load_out")) + QStringLiteral("/source.wcpl");
    pm.save_playlist(pid, out_path);
    REQUIRE(QFile::exists(out_path));

    FakeInteraction ui;
    PlaylistController pc(&pm, nullptr, nullptr);
    pc.set_interaction(&ui);

    const SortRule group_rule{SortType::Artist, Qt::AscendingOrder};
    const SortRule sort_rule{SortType::Title, Qt::DescendingOrder};
    pc.set_group_rules({group_rule});
    pc.set_sort_rules({sort_rule});

    // 取消选择文件: 不加载
    CHECK(!pc.load_playlist());
    CHECK(pc.playlists().size() == 1);

    ui.open_file = out_path;
    CHECK(pc.load_playlist());
    CHECK(pc.playlists().size() == 2);
    // 未显式请求分组时, 当前分组/排序规则保持不变
    const auto group_rules = pc.group_rules();
    REQUIRE(group_rules.size() == 1);
    CHECK(group_rules.first().type == SortType::Artist);
    CHECK(group_rules.first().order == Qt::AscendingOrder);
    const auto sort_rules = pc.sort_rules();
    REQUIRE(sort_rules.size() == 1);
    CHECK(sort_rules.first().type == SortType::Title);
    CHECK(sort_rules.first().order == Qt::DescendingOrder);
}

TEST_CASE("PlaylistController: 批量删除走批量接口, 单条删除才确认", "[playlist][controller]")
{
    PlaylistManager pm(nullptr, playlist_cache_dir(QStringLiteral("controller_remove_tracks")));
    pm.create_playlist();
    const PlaylistId pid = pm.get_playlists().first()->id();
    auto pl              = pm.find_playlist_by_id(pid);
    REQUIRE(pl != nullptr);

    const QString dir = temp_path(QStringLiteral("controller_remove_files"));
    const Track t1    = pl->add_track(make_audio_file(dir, QStringLiteral("1.mp3")));
    const Track t2    = pl->add_track(make_audio_file(dir, QStringLiteral("2.mp3")));
    const Track t3    = pl->add_track(make_audio_file(dir, QStringLiteral("3.mp3")));
    REQUIRE(pl->track_count() == 3u);

    FakeInteraction ui;
    PlaylistController pc(&pm, nullptr, nullptr);
    pc.set_interaction(&ui);

    ui.confirm_result = true;
    pc.remove_track(pid, t1.entry_id);
    CHECK(ui.confirm_calls == 1);
    CHECK(pl->track_count() == 2u);

    // 批量删除: 不逐条确认
    pc.remove_tracks(pid, {t2.entry_id, t3.entry_id});
    CHECK(ui.confirm_calls == 1);
    CHECK(pl->track_count() == 0u);
}
