#include "core/utils/media_file.hpp"
#include "core/utils/audio.hpp"

#include "support/helpers.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <cstring>

#include <catch2/catch_test_macros.hpp>

using namespace test_support;

namespace
{
/// 生成一个合法的最小 PCM WAV(0.05s 静音), 供 TagLib/FFmpeg 真实处理
QString make_wav(const QString& dir, const QString& name)
{
    QDir().mkpath(dir);
    const QString path         = dir + QLatin1Char('/') + name;

    constexpr int kSampleRate  = 8000;
    constexpr int kChannels    = 1;
    constexpr int kBits        = 16;
    constexpr int kFrames      = 400; // 0.05 s
    constexpr int kDataBytes   = kFrames * kChannels * (kBits / 8);
    constexpr int kHeaderBytes = 44;

    QByteArray data(kHeaderBytes + kDataBytes, '\0');
    auto put32 = [&data](int offset, quint32 value) {
        std::memcpy(data.data() + offset, &value, 4);
    };
    auto put16 = [&data](int offset, quint16 value) {
        std::memcpy(data.data() + offset, &value, 2);
    };

    std::memcpy(data.data(), "RIFF", 4);
    put32(4, static_cast<quint32>(36 + kDataBytes));
    std::memcpy(data.data() + 8, "WAVEfmt ", 8);
    put32(16, 16); // fmt chunk size
    put16(20, 1);  // PCM
    put16(22, kChannels);
    put32(24, kSampleRate);
    put32(28, kSampleRate * kChannels * (kBits / 8)); // byte rate
    put16(32, kChannels * (kBits / 8));               // block align
    put16(34, kBits);
    std::memcpy(data.data() + 36, "data", 4);
    put32(40, static_cast<quint32>(kDataBytes));

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return {};
    }
    f.write(data);
    f.close();
    return path;
}

/// 生成一个可解析的最小 MPEG-1 Layer III 文件(40 个 128kbps/44.1kHz 帧)
QString make_mp3(const QString& dir, const QString& name)
{
    QDir().mkpath(dir);
    const QString path = dir + QLatin1Char('/') + name;
    QByteArray frame(417, '\0');
    frame[0] = static_cast<char>(0xFF);
    frame[1] = static_cast<char>(0xFB); // MPEG1 / Layer III / no CRC
    frame[2] = static_cast<char>(0x90); // 128 kbps / 44.1 kHz
    frame[3] = 0x00;                    // stereo

    QByteArray data;
    for (int i = 0; i < 40; ++i) {
        data += frame;
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return {};
    }
    f.write(data);
    f.close();
    return path;
}
} // namespace

TEST_CASE("media_file: staging 命名与识别", "[utils][media_file]")
{
    const QString path    = QStringLiteral("/music/07 Bouncing Girl.wav");
    const QString staging = utils::media_file::staging_path_for(path);
    CHECK(staging == QStringLiteral("/music/.07 Bouncing Girl.wusic-edit.wav"));
    CHECK(utils::media_file::is_staging_path(staging));
    CHECK(!utils::media_file::is_staging_path(path));
    // 无扩展名也不产生尾点
    CHECK(utils::media_file::staging_path_for(QStringLiteral("/music/track"))
              .endsWith(QStringLiteral(".track.wusic-edit")));
}

TEST_CASE("media_file: staging 副本不被识别为音频", "[utils][media_file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString wav = make_wav(dir.path(), "a.wav");
    REQUIRE(!wav.isEmpty());
    CHECK(utils::audio::is_audio_file(utils::audio::to_fs_path(wav)));

    const QString staging = utils::media_file::staging_path_for(wav);
    REQUIRE(QFile::copy(wav, staging));
    CHECK(!utils::audio::is_audio_file(utils::audio::to_fs_path(staging)));
}

TEST_CASE("media_file: 提交 delta 是原子替换且原文件不被破坏", "[utils][media_file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString wav = make_wav(dir.path(), "song.wav");
    REQUIRE(!wav.isEmpty());
    REQUIRE(utils::media_file::probe_audio_container(wav));

    // 模拟"解码器已打开该文件": 保持一个读句柄
    QFile reader(wav);
    REQUIRE(reader.open(QIODevice::ReadOnly));
    const QByteArray before = reader.readAll();
    reader.seek(0);

    QMap<QString, QStringList> delta;
    delta.insert(QStringLiteral("TITLE"), {QStringLiteral("New Title")});
    delta.insert(QStringLiteral("ARTIST"), {QStringLiteral("Someone")});

    QString error;
    REQUIRE(utils::media_file::preflight_write(wav, &error));
    CHECK(utils::media_file::commit_delta(wav, delta, &error));

    // staging 已消失, 目标仍是可读音频
    CHECK(!QFileInfo::exists(utils::media_file::staging_path_for(wav)));
    CHECK(utils::media_file::probe_audio_container(wav));
    const TrackMetaData meta = utils::audio::parse_to_local_meta(wav);
    CHECK(meta.title == QStringLiteral("New Title"));
    CHECK(meta.artist == QStringLiteral("Someone"));

    // 已打开的读句柄仍读到完整旧内容(POSIX rename 语义)
    const QByteArray still = reader.readAll();
    CHECK(still == before);
    reader.close();
}

TEST_CASE("media_file: 预检拒绝不存在/不可读的目标", "[utils][media_file]")
{
    QString error;
    CHECK(!utils::media_file::preflight_write(QStringLiteral("/no/such/file.flac"), &error));
    CHECK(!error.isEmpty());

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString wav = make_wav(dir.path(), "b.wav");
    REQUIRE(!wav.isEmpty());
    CHECK(utils::media_file::preflight_write(wav, &error));
}

TEST_CASE("media_file: 提交失败时原文件字节不变", "[utils][media_file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString wav = make_wav(dir.path(), "keep.wav");
    REQUIRE(!wav.isEmpty());

    // 目标不是音频 → 写出的 staging 通不过探测, 不会 rename
    const QString text = dir.path() + "/fake.wav";
    {
        QFile f(text);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("this is not audio");
    }
    QFile probe(text);
    REQUIRE(probe.open(QIODevice::ReadOnly));
    const QByteArray before = probe.readAll();
    probe.close();

    QMap<QString, QStringList> delta;
    delta.insert(QStringLiteral("TITLE"), {QStringLiteral("x")});
    QString error;
    CHECK(!utils::media_file::commit_delta(text, delta, &error));
    CHECK(!error.isEmpty());

    QFile after(text);
    REQUIRE(after.open(QIODevice::ReadOnly));
    CHECK(after.readAll() == before);
    CHECK(!QFileInfo::exists(utils::media_file::staging_path_for(text)));
}

TEST_CASE("media_file: 清扫 staging 残留", "[utils][media_file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString wav = make_wav(dir.path(), "c.wav");
    REQUIRE(!wav.isEmpty());
    const QString staging = utils::media_file::staging_path_for(wav);
    REQUIRE(QFile::copy(wav, staging));
    REQUIRE(QFileInfo::exists(staging));

    CHECK(utils::media_file::sweep_staging({dir.path()}) == 1);
    CHECK(!QFileInfo::exists(staging));
    CHECK(QFileInfo::exists(wav)); // 原文件不受影响
    CHECK(utils::media_file::sweep_staging({dir.path()}) == 0);
}

TEST_CASE("media_file: MP3 标签提交(回归: 低 probe 分数不代表无效)", "[utils][media_file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString mp3 = make_mp3(dir.path(), "song.mp3");
    REQUIRE(!mp3.isEmpty());

    // 真实 MP3 的 buffer probe 分数可能低于任何固定阈值(实测 24),
    // 因此判定必须是"能解析出流信息且有有效音频流", 而不是分数。
    CHECK(utils::media_file::probe_audio_container(mp3));

    QMap<QString, QStringList> delta;
    delta.insert(QStringLiteral("TITLE"), {QStringLiteral("MP3 Title")});
    delta.insert(QStringLiteral("LYRICS"), {QStringLiteral("line")});
    QString error;
    REQUIRE(utils::media_file::preflight_write(mp3, &error));
    CHECK(utils::media_file::commit_delta(mp3, delta, &error));
    CHECK(utils::media_file::probe_audio_container(mp3));

    const TrackMetaData meta = utils::audio::parse_to_local_meta(mp3);
    CHECK(meta.title == QStringLiteral("MP3 Title"));
    CHECK(meta.lyrics.contains(QStringLiteral("line")));
    CHECK(!QFileInfo::exists(utils::media_file::staging_path_for(mp3)));
}

TEST_CASE("media_file: 图片改名成音频不能被接受(高 probe 分数也不代表音频)", "[utils][media_file]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString fake = dir.path() + "/cover.mp3";
    {
        QFile f(fake);
        REQUIRE(f.open(QIODevice::WriteOnly));
        // PNG: FFmpeg 会以很高的分数把它识别为 png_pipe, 但没有音频流
        f.write(QByteArray::fromHex("89504e470d0a1a0a"));
        f.write(QByteArray(256, '\0'));
    }
    CHECK(!utils::media_file::probe_audio_container(fake));
    CHECK(utils::media_file::looks_like_non_audio(fake));

    QFile reader(fake);
    REQUIRE(reader.open(QIODevice::ReadOnly));
    const QByteArray before = reader.readAll();
    reader.close();

    QMap<QString, QStringList> delta;
    delta.insert(QStringLiteral("TITLE"), {QStringLiteral("x")});
    QString error;
    CHECK(!utils::media_file::commit_delta(fake, delta, &error));
    CHECK(!error.isEmpty());

    QFile after(fake);
    REQUIRE(after.open(QIODevice::ReadOnly));
    CHECK(after.readAll() == before); // 原文件字节不变
}
