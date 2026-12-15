#include "core/utils/file.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("file: 原子写入创建并覆盖文件", "[utils][file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("data.json"));

    CHECK(utils::file::write_atomic(path, QByteArray("{\"a\":1}")).has_value());
    {
        QFile f(path);
        REQUIRE(f.open(QIODevice::ReadOnly));
        CHECK(f.readAll() == QByteArray("{\"a\":1}"));
    }

    CHECK(utils::file::write_atomic(path, QByteArray("second")).has_value());
    {
        QFile f(path);
        REQUIRE(f.open(QIODevice::ReadOnly));
        CHECK(f.readAll() == QByteArray("second"));
    }
    // 临时文件已随原子提交消失, 目录里只剩目标文件
    CHECK(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size() == 1);
}

TEST_CASE("file: 目标不可写时返回失败且不破坏原文件", "[utils][file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    const auto failed = utils::file::write_atomic(
        dir.filePath(QStringLiteral("missing/sub/file.txt")), QByteArray("x"));
    REQUIRE(!failed.has_value());
    CHECK(!failed.error().isEmpty());

    const QString path = dir.filePath(QStringLiteral("keep.txt"));
    REQUIRE(utils::file::write_atomic(path, QByteArray("original")).has_value());
    CHECK(!utils::file::write_atomic(dir.filePath(QStringLiteral("missing2/file.txt")),
                                     QByteArray("x"))
               .has_value());
    {
        QFile f(path);
        REQUIRE(f.open(QIODevice::ReadOnly));
        CHECK(f.readAll() == QByteArray("original"));
    }
}
