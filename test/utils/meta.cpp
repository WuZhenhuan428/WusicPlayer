#include "core/utils/meta.hpp"

#include <QSet>
#include <QString>

#include <catch2/catch_test_macros.hpp>

namespace
{
TrackMetaData sample_meta()
{
    TrackMetaData meta;
    meta.title        = QStringLiteral("Song Title");
    meta.artist       = QStringLiteral("Artist Name");
    meta.album        = QStringLiteral("Album Name");
    meta.album_artist = QStringLiteral("Album Artist");
    meta.genre        = QStringLiteral("Rock");
    meta.year         = 1999;
    meta.track_number = 3;
    meta.disc_number  = 1;
    meta.duration_s   = 245;
    meta.bitrate      = 320;
    meta.filename     = QStringLiteral("03 Song Title.flac");
    meta.filepath     = QStringLiteral("/music/Album Name/03 Song Title.flac");
    return meta;
}
} // namespace

TEST_CASE("meta pattern: 字面量与属性替换", "[utils][meta][pattern]")
{
    const TrackMetaData meta = sample_meta();

    // 纯字面量
    CHECK(utils::meta::format_pattern(QStringLiteral("WusicPlayer"), meta) ==
          QStringLiteral("WusicPlayer"));

    // 单个属性
    CHECK(utils::meta::format_pattern(QStringLiteral("${title}"), meta) ==
          QStringLiteral("Song Title"));

    // 多个属性 + 字面量(空格原样保留)
    CHECK(utils::meta::format_pattern(QStringLiteral("${title} - ${artist} [${album}]"), meta) ==
          QStringLiteral("Song Title - Artist Name [Album Name]"));

    // 空 pattern
    CHECK(utils::meta::format_pattern(QString(), meta).isEmpty());
}

TEST_CASE("meta pattern: 未知属性按字面量输出并可报告", "[utils][meta][pattern]")
{
    const TrackMetaData meta = sample_meta();
    const auto parsed =
        utils::meta::parse_pattern(QStringLiteral("${title} ${undefined_prop} ${artist}"));
    CHECK(parsed.unknown_properties == QStringList{QStringLiteral("undefined_prop")});
    CHECK(utils::meta::format_pattern(parsed, meta) ==
          QStringLiteral("Song Title ${undefined_prop} Artist Name"));

    // 同一个未知属性只记录一次
    const auto twice = utils::meta::parse_pattern(QStringLiteral("${x}${x}"));
    CHECK(twice.unknown_properties == QStringList{QStringLiteral("x")});
    CHECK(utils::meta::format_pattern(twice, meta) == QStringLiteral("${x}${x}"));
}

TEST_CASE("meta pattern: title 兜底为文件名", "[utils][meta][pattern]")
{
    TrackMetaData meta = sample_meta();
    meta.title.clear();
    CHECK(utils::meta::format_pattern(QStringLiteral("${title}"), meta) ==
          QStringLiteral("03 Song Title.flac"));

    // 没有 filename 时退回 filepath 的文件名
    meta.filename.clear();
    CHECK(utils::meta::format_pattern(QStringLiteral("${title}"), meta) ==
          QStringLiteral("03 Song Title.flac"));

    // 两者都没有 → 空
    meta.filepath.clear();
    CHECK(utils::meta::format_pattern(QStringLiteral("[${title}]"), meta) == QStringLiteral("[]"));
}

TEST_CASE("meta pattern: 其他空属性输出空串", "[utils][meta][pattern]")
{
    TrackMetaData meta = sample_meta();
    meta.album.clear();
    meta.composer.clear();
    CHECK(utils::meta::format_pattern(QStringLiteral("${album}/${composer}|"), meta) ==
          QStringLiteral("/|"));
    // 数值字段默认 0 会输出 "0"(不是空串)
    meta.year = 0;
    CHECK(utils::meta::format_pattern(QStringLiteral("${year}"), meta) == QStringLiteral("0"));
}

TEST_CASE("meta pattern: 别名与大小写不敏感", "[utils][meta][pattern]")
{
    const TrackMetaData meta = sample_meta();

    CHECK(utils::meta::format_pattern(QStringLiteral("${TITLE}"), meta) ==
          QStringLiteral("Song Title"));
    CHECK(utils::meta::format_pattern(QStringLiteral("${Album_Artist}"), meta) ==
          QStringLiteral("Album Artist"));
    CHECK(utils::meta::format_pattern(QStringLiteral("${album artist}"), meta) ==
          QStringLiteral("Album Artist"));

    // 别名
    CHECK(utils::meta::format_pattern(QStringLiteral("${duration}"), meta) ==
          QStringLiteral("245"));
    CHECK(utils::meta::format_pattern(QStringLiteral("${length}"), meta) == QStringLiteral("245"));
    CHECK(utils::meta::format_pattern(QStringLiteral("${track}"), meta) == QStringLiteral("3"));
    CHECK(utils::meta::format_pattern(QStringLiteral("${disc}"), meta) == QStringLiteral("1"));
    CHECK(utils::meta::format_pattern(QStringLiteral("${path}"), meta) ==
          QStringLiteral("/music/Album Name/03 Song Title.flac"));

    // 规范名与别名指向同一字段
    CHECK(utils::meta::canonical_property_name(QStringLiteral("duration")) ==
          QStringLiteral("duration_s"));
    CHECK(utils::meta::canonical_property_name(QStringLiteral(" Album-Artist ")) ==
          QStringLiteral("album_artist"));
    CHECK(utils::meta::canonical_property_name(QStringLiteral("nope")).isEmpty());
}

TEST_CASE("meta pattern: 语法边界(未闭合/转义/空白)", "[utils][meta][pattern]")
{
    const TrackMetaData meta = sample_meta();

    // 未闭合的 ${ → 原样输出(不吞掉后续内容)
    CHECK(utils::meta::format_pattern(QStringLiteral("${title"), meta) ==
          QStringLiteral("${title"));
    CHECK(utils::meta::format_pattern(QStringLiteral("${title} ${"), meta) ==
          QStringLiteral("Song Title ${"));

    // $$ 转义为字面量 $, 因此 $${title} 输出 ${title}
    CHECK(utils::meta::format_pattern(QStringLiteral("$${title}"), meta) ==
          QStringLiteral("${title}"));
    CHECK(utils::meta::format_pattern(QStringLiteral("$$${title}"), meta) ==
          QStringLiteral("$Song Title"));

    // 空占位符 → 原样输出
    CHECK(utils::meta::format_pattern(QStringLiteral("${}"), meta) == QStringLiteral("${}"));
    CHECK(utils::meta::parse_pattern(QStringLiteral("${}")).unknown_properties ==
          QStringList{QString()});

    // 空白原样保留(不经 std::string 入口时不裁剪)
    CHECK(utils::meta::format_pattern(QStringLiteral("  ${title}  "), meta) ==
          QStringLiteral("  Song Title  "));

    // std::string 入口(历史上会裁剪首尾空白)
    CHECK(utils::meta::parse_pattern(meta, "  ${title} / ${artist}  ") ==
          "Song Title / Artist Name");
}

TEST_CASE("meta pattern: 片段结构与属性清单", "[utils][meta][pattern]")
{
    const auto parsed = utils::meta::parse_pattern(QStringLiteral("a${title}b${year}c"));
    REQUIRE(parsed.segments.size() == 5);
    CHECK(!parsed.segments[0].is_property);
    CHECK(parsed.segments[0].text == QStringLiteral("a"));
    CHECK(parsed.segments[1].is_property);
    CHECK(parsed.segments[1].text == QStringLiteral("title"));
    CHECK(parsed.segments[2].text == QStringLiteral("b"));
    CHECK(parsed.segments[3].text == QStringLiteral("year"));
    CHECK(parsed.segments[4].text == QStringLiteral("c"));
    CHECK(parsed.has_properties());
    CHECK(parsed.property_names() ==
          (QStringList{QStringLiteral("title"), QStringLiteral("year")}));

    // 相邻字面量合并
    const auto merged = utils::meta::parse_pattern(QStringLiteral("$$$$"));
    REQUIRE(merged.segments.size() == 1);
    CHECK(merged.segments[0].text == QStringLiteral("$$"));

    // 无属性
    CHECK(!utils::meta::parse_pattern(QStringLiteral("plain")).has_properties());

    // 属性清单包含规范名与别名, 且不含 pattern 外的字段(如 validity 枚举)
    const QStringList names = utils::meta::pattern_property_names();
    CHECK(names.contains(QStringLiteral("title")));
    CHECK(names.contains(QStringLiteral("album_artist")));
    CHECK(names.contains(QStringLiteral("duration_s")));
    CHECK(names.contains(QStringLiteral("duration"))); // 别名
    CHECK(!names.contains(QStringLiteral("validity")));
}

TEST_CASE("meta pattern: 字段表与 TrackMetaData 保持同步", "[utils][meta][pattern]")
{
    // 逐字段赋值后用 pattern 读回, 防止字段表遗漏/写错映射
    TrackMetaData meta;
    meta.album                                      = QStringLiteral("a1");
    meta.album_artist                               = QStringLiteral("a2");
    meta.artist                                     = QStringLiteral("a3");
    meta.bitrate                                    = 11;
    meta.comment                                    = QStringLiteral("a5");
    meta.composer                                   = QStringLiteral("a6");
    meta.date                                       = QStringLiteral("a7");
    meta.disc_number                                = 12;
    meta.disc_total                                 = 13;
    meta.duration_s                                 = 14;
    meta.encoder                                    = QStringLiteral("a10");
    meta.filepath                                   = QStringLiteral("a11");
    meta.filename                                   = QStringLiteral("a12");
    meta.genre                                      = QStringLiteral("a13");
    meta.lyrics                                     = QStringLiteral("a14");
    meta.start_at                                   = 15;
    meta.title                                      = QStringLiteral("a16");
    meta.track_number                               = 17;
    meta.year                                       = 18;
    meta.unreadable_reason                          = QStringLiteral("a20");
    meta.is_valid                                   = true;

    const QVector<QPair<QString, QString>> expected = {
        {"album", "a1"},      {"album_artist", "a2"},
        {"artist", "a3"},     {"bitrate", "11"},
        {"comment", "a5"},    {"composer", "a6"},
        {"date", "a7"},       {"disc_number", "12"},
        {"disc_total", "13"}, {"duration_s", "14"},
        {"encoder", "a10"},   {"filepath", "a11"},
        {"filename", "a12"},  {"genre", "a13"},
        {"lyrics", "a14"},    {"start_at", "15"},
        {"title", "a16"},     {"track_number", "17"},
        {"year", "18"},       {"unreadable_reason", "a20"},
        {"is_valid", "true"},
    };
    for (const auto& [name, value] : expected) {
        const QString pattern = QStringLiteral("${%1}").arg(name);
        INFO("field: " << name.toStdString());
        CHECK(utils::meta::format_pattern(pattern, meta) == value);
    }
}
