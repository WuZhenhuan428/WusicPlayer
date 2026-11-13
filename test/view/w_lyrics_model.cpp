#include "view/side_panel/w_lyrics_model.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

namespace
{
void write_file(const QString& path, const QByteArray& content)
{
    QFile f(path);
    REQUIRE(f.open(QIODevice::WriteOnly));
    f.write(content);
}
} // namespace

TEST_CASE("WLyricsModel: 明确标记歌词来源", "[view][lyrics]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    const QString audio = dir.path() + "/song.mp3";
    write_file(audio, "not real audio");
    const QString sidecar = dir.path() + "/song.lrc";
    write_file(sidecar, "[00:00.00] sidecar line\n[00:01.00] second");
    const QString external = dir.path() + "/elsewhere.lrc";
    write_file(external, "[00:00.00] external line");

    WLyricsModel model;

    // ---- 标签内置 ----
    CHECK(model.set_raw_lyrics(QStringLiteral("[00:00.00] tag line"), LyricsSource::Tag));
    CHECK(model.lyrics_source() == LyricsSource::Tag);
    CHECK(model.lyrics_source_path().isEmpty());

    // ---- 同目录同名 .lrc ----
    CHECK(model.set_local_lrc(audio));
    CHECK(model.lyrics_source() == LyricsSource::Sidecar);
    CHECK(model.lyrics_source_path() == sidecar);
    CHECK(model.raw_lyrics_text().contains("sidecar line"));

    // ---- 手动指定的外部文件 ----
    CHECK(model.set_lrc_file_path(external));
    CHECK(model.lyrics_source() == LyricsSource::External);
    CHECK(model.lyrics_source_path() == external);
    CHECK(model.raw_lyrics_text().contains("external line"));

    // ---- 默认提示信息: 不是真歌词 ----
    TrackMetaData meta;
    meta.title    = QStringLiteral("Title");
    meta.artist   = QStringLiteral("Artist");
    meta.album    = QStringLiteral("Album");
    meta.is_valid = true;
    meta.filepath = audio;
    model.set_default_info(meta);
    CHECK(model.lyrics_source() == LyricsSource::None);
    CHECK(model.lyrics_source_path().isEmpty());

    // ---- 空文本清空来源 ----
    CHECK(model.set_local_lrc(audio));
    CHECK(model.lyrics_source() == LyricsSource::Sidecar);
    CHECK(!model.set_raw_lyrics(QString(), LyricsSource::Tag));
    CHECK(model.lyrics_source() == LyricsSource::None);
}
