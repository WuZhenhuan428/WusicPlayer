#include "model/library/library_browse_model.h"
#include "model/library/library_manager.h"
#include "support/library_helpers.hpp"
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <catch2/catch_test_macros.hpp>

using namespace test_support;

namespace
{
void scan_music(LibraryManager* lib, const QString& db_path, const QString& music_root,
                int expected)
{
    QEventLoop loop;
    bool scanned = false;
    QObject::connect(lib, &LibraryManager::sgn_scan_finished, &loop, [&]() {
        scanned = true;
        loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit); // 超时保护
    CHECK(lib->initialize(db_path));
    lib->add_watched_folder(music_root);
    loop.exec();
    CHECK(scanned);
    CHECK(lib->track_count() == expected);
}

QString leaf_title(LibraryBrowseModel* model, const QModelIndex& group, int row)
{
    const QModelIndex idx = model->index(row, 0, group);
    return model->data(idx, Qt::DisplayRole).toString();
}

} // namespace

TEST_CASE("LibraryBrowseModel: 分组/排序/展示", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_root;
    CHECK(data_dir.isValid());
    CHECK(music_root.isValid());
    if (!data_dir.isValid() || !music_root.isValid()) {
        return;
    }

    // 目录结构:A/{alpha,beta}.mp3、B/gamma.flac(假文件 → 无标签,回退文件名)
    make_audio_file(music_root.path() + "/A", "alpha.mp3");
    make_audio_file(music_root.path() + "/A", "beta.mp3");
    make_audio_file(music_root.path() + "/B", "gamma.flac");

    LibraryManager lib;
    scan_music(&lib, data_dir.filePath("lib.db"), music_root.path(), 3);

    LibraryBrowseModel model(&lib);
    CHECK(model.grouping() == LibraryGrouping::Artist); // 默认分类
    CHECK(model.columnCount() == 4);

    // ---- folder 分组 ----
    model.set_grouping(LibraryGrouping::Folder);
    CHECK(model.rowCount() == 2); // 两个目录
    const QModelIndex g0 = model.index(0, 0);
    const QModelIndex g1 = model.index(1, 0);
    CHECK((g0.isValid() && g1.isValid()));
    CHECK(!g0.parent().isValid()); // 分组节点挂在根
    CHECK(model.parent(g0) == QModelIndex());
    CHECK(model.rowCount(g0) >= 1);
    CHECK(model.rowCount(g0) + model.rowCount(g1) == 3);

    // 组内曲目行:parent 正确、行数据为文件名(无标签回退)
    const QModelIndex leaf = model.index(0, 0, g0);
    CHECK(leaf.isValid());
    CHECK(model.parent(leaf) == g0);
    const QString title0 = model.data(leaf, Qt::DisplayRole).toString();
    CHECK((title0 == "alpha.mp3" || title0 == "beta.mp3"));

    // track_id_at:叶节点可解析,分组节点不可
    const auto tid = model.track_id_at(leaf);
    CHECK(tid.has_value());
    CHECK(!model.track_id_at(g0).has_value());
    CHECK(!model.track_id_at(QModelIndex()).has_value());

    // 无效索引
    CHECK(model.index(99, 0) == QModelIndex());
    CHECK(model.index(0, 0, leaf) == QModelIndex()); // 叶节点没有子

    // ---- 平铺(none):单组 All Tracks ----
    model.set_grouping(LibraryGrouping::None);
    CHECK(model.rowCount() == 1);
    const QModelIndex g_all = model.index(0, 0);
    CHECK(g_all.isValid());
    CHECK(model.data(g_all, Qt::DisplayRole).toString().contains("All Tracks"));
    CHECK(model.rowCount(g_all) == 3);

    // ---- 空标签分类:artist 回退 "Unknown Artist";year=0 → "(Unknown)" ----
    model.set_grouping(LibraryGrouping::Artist);
    CHECK(model.rowCount() == 1);
    const QModelIndex g_unk = model.index(0, 0);
    CHECK(model.data(g_unk, Qt::DisplayRole).toString().contains("Unknown Artist"));
    CHECK(model.rowCount(g_unk) == 3);

    model.set_grouping(LibraryGrouping::Year);
    CHECK(model.rowCount() == 1); // 无年份 → "(Unknown)" 组
    CHECK(model.data(model.index(0, 0), Qt::DisplayRole).toString().contains("(Unknown)"));
    CHECK(model.rowCount(model.index(0, 0)) == 3);
    model.set_grouping(LibraryGrouping::Genre);
    CHECK(model.rowCount() == 1);

    // ---- FTS5 搜索:结果按当前分类分组 ----
    model.set_grouping(LibraryGrouping::Folder);
    model.set_keyword("gamma");
    CHECK(model.rowCount() == 1); // 只命中 B 目录
    const QModelIndex g_hit = model.index(0, 0);
    CHECK(model.rowCount(g_hit) == 1);
    CHECK(leaf_title(&model, g_hit, 0) == "gamma.flac");
    const auto hit_tid = model.track_id_at(model.index(0, 0, g_hit));
    CHECK(hit_tid.has_value());

    // 无命中 → 空
    model.set_keyword("zzz_no_such");
    CHECK(model.rowCount() == 0);

    // 清空关键字 → 回退全量
    model.set_keyword("");
    CHECK(model.rowCount() == 2);

    // ---- header ----
    CHECK(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "Title");
    CHECK(model.headerData(1, Qt::Horizontal, Qt::DisplayRole).toString() == "Artist");
    CHECK(model.headerData(3, Qt::Horizontal, Qt::DisplayRole).toString() == "Duration");
}

TEST_CASE("LibraryBrowseModel: 重新注入库", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_root;
    CHECK(data_dir.isValid());
    CHECK(music_root.isValid());
    if (!data_dir.isValid() || !music_root.isValid()) {
        return;
    }
    make_audio_file(music_root.path() + "/A", "alpha.mp3");
    make_audio_file(music_root.path() + "/B", "beta.mp3");

    LibraryManager lib;
    scan_music(&lib, data_dir.filePath("lib.db"), music_root.path(), 2);

    // 先以空库构造,后注入
    LibraryBrowseModel model(nullptr);
    CHECK(model.rowCount() == 0);
    model.set_grouping(LibraryGrouping::Folder);
    model.set_keyword("beta");
    model.set_library(&lib);
    CHECK(model.rowCount() == 1); // 命中 B(关键字保留)
    CHECK(model.rowCount(model.index(0, 0)) == 1);
    CHECK(leaf_title(&model, model.index(0, 0), 0) == "beta.mp3");
}

TEST_CASE("LibraryBrowseModel: 表头列可编辑", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_root;
    CHECK(data_dir.isValid());
    CHECK(music_root.isValid());
    if (!data_dir.isValid() || !music_root.isValid()) {
        return;
    }

    make_audio_file(music_root.path() + "/A", "alpha.mp3");

    LibraryManager lib;
    scan_music(&lib, data_dir.filePath("lib.db"), music_root.path(), 1);

    LibraryBrowseModel model(&lib);
    model.set_grouping(LibraryGrouping::Folder);
    REQUIRE(model.columnCount() == 4);
    CHECK(model.get_columns().at(0).sort_type == SortType::Title);

    const QModelIndex group = model.index(0, 0);
    REQUIRE(group.isValid());
    const QModelIndex leaf = model.index(0, 0, group);
    REQUIRE(leaf.isValid());

    // ---- 插入列: 位置与字段生效 ----
    model.insert_column(0, TableColumn{"File", SortType::Filename});
    CHECK(model.columnCount() == 5);
    CHECK(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "File");
    CHECK(model.data(model.index(0, 0, group), Qt::DisplayRole).toString() == "alpha.mp3");
    // 原第 0 列右移一位, 仍是 Title
    CHECK(model.headerData(1, Qt::Horizontal, Qt::DisplayRole).toString() == "Title");
    CHECK(model.data(model.index(0, 1, group), Qt::DisplayRole).toString() == "alpha.mp3");

    // ---- Duration 列格式化 ----
    const int duration_col = model.columnCount() - 1;
    CHECK(model.get_columns().at(duration_col).sort_type == SortType::Duration);
    CHECK(
        model.data(model.index(0, duration_col, group), Qt::DisplayRole).toString().contains(':'));
    // 越界列不再返回内容
    CHECK(!model.data(model.index(0, model.columnCount(), group), Qt::DisplayRole).isValid());

    // ---- 重命名列 ----
    model.rename_column(0, QStringLiteral("Name"));
    CHECK(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "Name");

    // ---- 删除列 ----
    model.remove_column(0);
    CHECK(model.columnCount() == 4);
    CHECK(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "Title");

    // ---- 至少保留一列 ----
    while (model.columnCount() > 1) {
        model.remove_column(0);
    }
    CHECK(model.columnCount() == 1);
    model.remove_column(0);
    CHECK(model.columnCount() == 1);

    // ---- set_columns: 空列表回落到默认列 ----
    model.set_columns({});
    CHECK(model.columnCount() == 4);
    CHECK(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "Title");
}

TEST_CASE("LibraryBrowseModel: 元数据刷新分档", "[library]")
{
    QTemporaryDir data_dir;
    QTemporaryDir music_root;
    CHECK(data_dir.isValid());
    CHECK(music_root.isValid());
    if (!data_dir.isValid() || !music_root.isValid()) {
        return;
    }

    make_audio_file(music_root.path() + "/A", "alpha.mp3");
    LibraryManager lib;
    scan_music(&lib, data_dir.filePath("lib.db"), music_root.path(), 1);

    LibraryBrowseModel model(&lib);
    model.set_grouping(LibraryGrouping::Artist); // 分组依赖 artist

    int resets = 0;
    QObject::connect(&model, &QAbstractItemModel::modelReset, &model, [&] { ++resets; });

    // 只改歌词: 既不是分组键也不在显示列 → 不动
    model.on_meta_updated({music_root.path() + "/A/alpha.mp3"},
                          QSet<QString>{QStringLiteral("lyrics")});
    CHECK(resets == 0);

    // 改 artist: 命中分组键 → 重建
    model.on_meta_updated({music_root.path() + "/A/alpha.mp3"},
                          QSet<QString>{QStringLiteral("artist")});
    CHECK(resets == 1);

    // 改显示列(album)但不是分组键 → 仍需刷新显示内容
    model.on_meta_updated({music_root.path() + "/A/alpha.mp3"},
                          QSet<QString>{QStringLiteral("album")});
    CHECK(resets == 2);
}
