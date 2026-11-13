#include "core/utils/lyrics.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("lyrics: sidecar 路径与保存计划", "[utils][lyrics]")
{
    const QString audio = QStringLiteral("/music/Album/07 Song.flac");
    CHECK(utils::lyrics::sidecar_path_for(audio) == QStringLiteral("/music/Album/07 Song.lrc"));
    CHECK(utils::lyrics::sidecar_path_for(QString()).isEmpty());

    // 标签内置 → 写回标签
    {
        const auto plan = utils::lyrics::plan_save(LyricsSource::Tag, audio, QString());
        CHECK(plan.target == utils::lyrics::SavePlan::Target::Tag);
        CHECK(plan.file_path.isEmpty());
    }

    // sidecar → 写回该 .lrc
    {
        const QString lrc = QStringLiteral("/music/Album/07 Song.lrc");
        const auto plan   = utils::lyrics::plan_save(LyricsSource::Sidecar, audio, lrc);
        CHECK(plan.target == utils::lyrics::SavePlan::Target::File);
        CHECK(plan.file_path == lrc);
    }

    // 外部文件 → 写回该文件
    {
        const QString lrc = QStringLiteral("/home/u/lyrics/custom.lrc");
        const auto plan   = utils::lyrics::plan_save(LyricsSource::External, audio, lrc);
        CHECK(plan.target == utils::lyrics::SavePlan::Target::File);
        CHECK(plan.file_path == lrc);
    }

    // 尚无歌词 → 新建同目录 sidecar(不动音频文件)
    {
        const auto plan = utils::lyrics::plan_save(LyricsSource::None, audio, QString());
        CHECK(plan.target == utils::lyrics::SavePlan::Target::File);
        CHECK(plan.file_path == QStringLiteral("/music/Album/07 Song.lrc"));
        CHECK(plan.create_new);
    }

    // 缺少音频路径 → 无处可写
    {
        CHECK(utils::lyrics::plan_save(LyricsSource::Tag, QString(), QString()).target ==
              utils::lyrics::SavePlan::Target::None);
        CHECK(utils::lyrics::plan_save(LyricsSource::None, QString(), QString()).target ==
              utils::lyrics::SavePlan::Target::None);
    }
}

TEST_CASE("lyrics: 写文本文件(含创建父目录)", "[utils][lyrics]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path = dir.path() + "/nested/deep/song.lrc";
    const QString text = QStringLiteral("[00:00.00] line one\n[00:01.00] line two");

    CHECK(utils::lyrics::write_text_file(path, text));

    QFile f(path);
    REQUIRE(f.open(QIODevice::ReadOnly));
    CHECK(QString::fromUtf8(f.readAll()) == text);

    CHECK(!utils::lyrics::write_text_file(QString(), text));
}
