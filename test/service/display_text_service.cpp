#include "service/display_text_service.h"

#include <QJsonObject>
#include <QSignalSpy>

#include <catch2/catch_test_macros.hpp>

namespace
{
TrackMetaData sample_meta()
{
    TrackMetaData meta;
    meta.title    = QStringLiteral("Song Title");
    meta.artist   = QStringLiteral("Artist Name");
    meta.album    = QStringLiteral("Album Name");
    meta.filename = QStringLiteral("01 Song.flac");
    meta.filepath = QStringLiteral("/music/Album Name/01 Song.flac");
    return meta;
}
} // namespace

TEST_CASE("DisplayTextService: 默认 pattern 与回退", "[service][display_text]")
{
    DisplayTextService service;
    // 默认 pattern 以程序名结尾(测试进程下即测试可执行名, 故与常量比较)
    CHECK(service.pattern() == DisplayTextService::default_pattern());
    CHECK(service.pattern().startsWith(QStringLiteral("${title} - ${artist} - ")));
    CHECK(service.pattern().endsWith(DisplayTextService::application_title()));
    // 尚无曲目 → 程序名
    CHECK(service.display_text() == DisplayTextService::application_title());
}

TEST_CASE("DisplayTextService: 切歌时格式化并广播", "[service][display_text]")
{
    DisplayTextService service;
    QSignalSpy spy(&service, &DisplayTextService::sgn_display_text_changed);

    QVERIFY2(service.set_pattern(QStringLiteral("${title} @ ${album}")), "pattern should apply");
    service.update_meta(sample_meta());

    CHECK(service.display_text() == QStringLiteral("Song Title @ Album Name"));
    REQUIRE(spy.count() >= 1);
    CHECK(spy.last().at(0).toString() == QStringLiteral("Song Title @ Album Name"));

    // 标题为空 → 兜底文件名
    TrackMetaData no_title = sample_meta();
    no_title.title.clear();
    service.update_meta(no_title);
    CHECK(service.display_text() == QStringLiteral("01 Song.flac @ Album Name"));
}

TEST_CASE("DisplayTextService: 未知属性被拒绝且不改变当前状态", "[service][display_text]")
{
    DisplayTextService service;
    REQUIRE(service.set_pattern(QStringLiteral("${title}")));

    QStringList unknown;
    CHECK(!service.set_pattern(QStringLiteral("${title} ${nope}"), &unknown));
    CHECK(unknown == QStringList{QStringLiteral("nope")});
    CHECK(service.pattern() == QStringLiteral("${title}")); // 保持原值
}

TEST_CASE("DisplayTextService: 空 pattern 回退程序名", "[service][display_text]")
{
    DisplayTextService service;
    REQUIRE(service.set_pattern(QString()));
    service.update_meta(sample_meta());
    CHECK(service.display_text() == DisplayTextService::application_title());
}

TEST_CASE("DisplayTextService: 配置往返与非法配置回退默认", "[service][display_text]")
{
    {
        DisplayTextService service;
        REQUIRE(service.set_pattern(QStringLiteral("${artist} - ${title}")));
        const QJsonObject saved = service.save_to_json();
        CHECK(saved.value("pattern").toString() == QStringLiteral("${artist} - ${title}"));

        DisplayTextService reloaded;
        reloaded.load_from_json(saved);
        CHECK(reloaded.pattern() == QStringLiteral("${artist} - ${title}"));
    }

    // 缺键 → 默认
    {
        DisplayTextService service;
        REQUIRE(service.set_pattern(QStringLiteral("${title}")));
        service.load_from_json(QJsonObject{});
        CHECK(service.pattern() == DisplayTextService::default_pattern());
    }

    // ConfigManager::load_all() 传的是整个配置根: 需按 sub_key 读取
    {
        DisplayTextService service;
        QJsonObject root;
        root["display_text"] = QJsonObject{{"pattern", QStringLiteral("${album}")}};
        service.load_from_json(root);
        CHECK(service.pattern() == QStringLiteral("${album}"));
    }

    // 历史配置含未知属性 → 回退默认(避免界面出现字面量占位符)
    {
        DisplayTextService service;
        QJsonObject bad;
        bad["pattern"] = QStringLiteral("${title} ${unknown_thing}");
        service.load_from_json(bad);
        CHECK(service.pattern() == DisplayTextService::default_pattern());
    }
}

TEST_CASE("DisplayTextService: preview 使用最近一次元数据", "[service][display_text]")
{
    DisplayTextService service;
    // 尚无曲目: 用空元数据格式化, 全是字面量与兜底
    CHECK(service.preview(QStringLiteral("[${title}]")) == QStringLiteral("[]"));

    service.update_meta(sample_meta());
    CHECK(service.preview(QStringLiteral("[${title}]")) == QStringLiteral("[Song Title]"));
    // preview 不改变当前生效的 pattern
    CHECK(service.pattern() == DisplayTextService::default_pattern());
}
