#include "core/dsl/registry.h"
#include "core/dsl/ast.h"
#include "core/dsl/lexer.h"
#include "core/dsl/parser.h"
#include <QString>
#include <QStringView>
#include <catch2/catch_test_macros.hpp>

using namespace dsl;

/// 解析 + 静态校验。
static Program parse_validate(const QString& src, bool* ok = nullptr)
{
    Lexer lexer{QStringView(src)};
    const auto toks = lexer.tokenize();
    Parser p(toks);
    auto pr = p.parse();
    if (!pr.ok) {
        if (ok)
            *ok = false;
        return pr;
    }
    const bool v = Registry::instance().validate(pr);
    if (ok)
        *ok = v;
    return pr;
}

TEST_CASE("所有属性可作为 sort 键并规范化(别名 → 规范名)", "[dsl][registry]")
{
    const char* props[] = {"title",    "artist",   "album",      "album_artist", "genre",
                           "composer", "comment",  "lyrics",     "encoder",      "date",
                           "filename", "filepath", "directory",  "extension",    "year",
                           "track",    "disc",     "disc_total", "duration",     "bitrate",
                           "start_at", "index",    "missing"};
    for (const char* p : props) {
        bool ok = false;
        auto pr = parse_validate(QStringLiteral("sort { %1 }").arg(QLatin1String(p)), &ok);
        INFO("property: " << p << " error: " << pr.error.toStdString());
        CHECK(ok);
    }
}

TEST_CASE("别名解析与规范化", "[dsl][registry]")
{
    {
        bool ok = false;
        auto pr = parse_validate(QStringLiteral("sort { track_number asc; folder desc }"), &ok);
        CHECK(ok);
        CHECK(pr.sort.size() == 2);
        CHECK(pr.sort[0].property == QStringLiteral("track"));
        CHECK(pr.sort[1].property == QStringLiteral("directory"));
    }

    {
        bool ok = false;
        auto pr = parse_validate(QStringLiteral("group { length; path }"), &ok);
        CHECK(ok);
        CHECK(pr.group[0].property == QStringLiteral("duration"));
        CHECK(pr.group[1].property == QStringLiteral("directory"));
    }

    {
        bool ok = false;
        auto pr = parse_validate(QStringLiteral("bucket { if disc_number > 1 then \"x\" }"), &ok);
        CHECK(ok);
        CHECK(node_to_string(pr.bucket[0].cond) == QStringLiteral("(> disc 1)"));
    }
}

TEST_CASE("未知属性", "[dsl][registry]")
{
    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("sort { foobar }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("unknown property 'foobar'")));
    }

    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("bucket { if year > nope then \"x\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("unknown property 'nope'")));
    }
}

TEST_CASE("未知函数", "[dsl][registry]")
{
    bool ok = true;
    auto pr =
        parse_validate(QStringLiteral("bucket { if containsx(title, \"a\") then \"x\" }"), &ok);
    CHECK(!ok);
    CHECK(pr.error.contains(QStringLiteral("unknown function 'containsx'")));
}

TEST_CASE("类型检查", "[dsl][registry]")
{
    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("bucket { if year and missing then \"x\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("expected bool, got int")));
    }

    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("bucket { if year + \"x\" == 1 then \"x\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("expected int, got string")));
    }

    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("bucket { if year == \"x\" then \"x\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("must have the same type")));
    }

    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("bucket { if missing < missing then \"x\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("requires numeric or string operands")));
    }

    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("bucket { if year then \"a\" else \"b\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("condition must be bool")));
    }

    {
        bool ok = true;
        auto pr =
            parse_validate(QStringLiteral("bucket { if year > 0 then missing ? \"a\" : 5 }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("branches of ternary")));
    }

    {
        bool ok = true;
        auto pr =
            parse_validate(QStringLiteral("bucket { if contains(title, 5) then \"x\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("expected string, got int")));
    }
}

TEST_CASE("合法组合通过", "[dsl][registry]")
{
    bool ok = false;
    auto pr = parse_validate(
        QStringLiteral("bucket {\n"
                       "    if year >= 2010 and genre == \"摇滚\" then \"现代\"\n"
                       "    elif duration < 180 then duration < 90 ? \"很短\" : \"短\"\n"
                       "    else \"其他\"\n"
                       "}\n"
                       "sort { album_artist asc; album asc; disc asc; track asc }"),
        &ok);
    CHECK(ok);
}

TEST_CASE("null 兼容", "[dsl][registry]")
{
    {
        bool ok = false;
        auto pr = parse_validate(
            QStringLiteral("bucket { if year == null then \"未知年代\" else \"有\" }"), &ok);
        CHECK(ok);
    }

    {
        bool ok = false;
        auto pr = parse_validate(QStringLiteral("bucket { if year < null then \"x\" }"), &ok);
        CHECK(ok); // 运行时返回 null → false
    }
}

TEST_CASE("in 变参", "[dsl][registry]")
{
    {
        bool ok = false;
        auto pr = parse_validate(
            QStringLiteral("bucket { if in(genre, \"摇滚\", \"金属\") then \"x\" }"), &ok);
        CHECK(ok);
    }

    {
        bool ok = true;
        auto pr =
            parse_validate(QStringLiteral("bucket { if in(genre, \"摇滚\", 5) then \"x\" }"), &ok);
        CHECK(!ok);
    }

    {
        bool ok = true;
        auto pr = parse_validate(QStringLiteral("bucket { if in(genre) then \"x\" }"), &ok);
        CHECK(!ok);
        CHECK(pr.error.contains(QStringLiteral("at least 2")));
    }
}

TEST_CASE("保留字作属性 → 未知属性(parser 已接受, registry 拒绝)", "[dsl][registry]")
{
    bool ok = true;
    auto pr = parse_validate(QStringLiteral("sort { and }"), &ok);
    CHECK(!ok);
    CHECK(pr.error.contains(QStringLiteral("unknown property 'and'")));
}

TEST_CASE("字符串函数与数值运算", "[dsl][registry]")
{
    {
        bool ok = false;
        auto pr = parse_validate(
            QStringLiteral("bucket { if matches(title, \"^L.*\") and len(artist) > 3 then \"x\" }"),
            &ok);
        CHECK(ok);
    }

    {
        bool ok = false;
        auto pr = parse_validate(
            QStringLiteral("bucket { if upper(genre) == \"ROCK\" then \"x\" }"), &ok);
        CHECK(ok);
    }

    {
        bool ok = false;
        auto pr =
            parse_validate(QStringLiteral("bucket { if year / 10 * 10 == 2020 then \"x\" }"), &ok);
        CHECK(ok);
    }
}
