#include "core/utils/path.hpp"

#include <QDir>
#include <QString>
#include <QStringList>

#include <catch2/catch_test_macros.hpp>

using namespace utils::path;

TEST_CASE("path: 规范化与大小写折叠", "[utils][path]")
{
    // 相对路径 → 绝对路径
    const QString rel = "relative_dir/foo.mp3";
    CHECK(normalize_path(rel) == normalize_path(QDir::current().filePath(rel)));

    // 不存在文件:canonical 回退绝对路径
    const QString abs = QDir::current().absoluteFilePath("definitely_not_exists_x.mp3");
    CHECK(canonical_path(abs) == abs);

#ifdef Q_OS_WIN
    CHECK(case_fold("AbC") == "abc");
#else
    CHECK(case_fold("AbC") == "AbC");
#endif
}

#ifdef Q_OS_UNIX
TEST_CASE("path: 解析带版本号的 .so 文件名", "[utils][path]")
{
    const QString root    = "/abs/path/";

    const QStringList sos = {
        "bar.so.11",
        "baz.so.11.22",
        "foobar.so.11.22.33",
    };

    const QString normal        = "foo.so";

    const QStringList err_paths = {
        "is_path.so.6.9/",
        "have_no_dot_so",
        "suffixes_too_long.so.11.22.33.44",
        "have_empty_fileld_1.so..2.3",
        "have_empty_fileld_2.so.1..3",
        "have_empty_fileld_3.so.1.2.",
    };

    // 普通 .so 不是版本化文件名
    CHECK(contains_suffix(normal, {"so"}));
    CHECK(!parse_versioned_unix_so(normal).has_value());

    // 相对路径
    for (const auto& path : sos) {
        CHECK(parse_versioned_unix_so(path).has_value());
    }

    // 绝对路径
    for (const auto& path : sos) {
        CHECK(parse_versioned_unix_so(root + path).has_value());
    }

    // 非法格式
    for (const auto& err : err_paths) {
        CHECK(!parse_versioned_unix_so(err).has_value());
    }
}
#endif
