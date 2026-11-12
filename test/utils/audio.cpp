#include "core/utils/audio.hpp"

#include "support/helpers.hpp"

#include <QFile>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

using namespace test_support;

TEST_CASE("audio: 递归查找音频文件并识别扩展名", "[utils][audio]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    make_audio_file(dir.path(), "top.mp3");
    make_audio_file(dir.path() + "/sub", "nested.flac");

    QFile txt(dir.path() + "/notes.txt");
    REQUIRE(txt.open(QIODevice::WriteOnly));
    txt.write("not audio");
    txt.close();

    const auto files = utils::audio::find_all(dir.path());
    CHECK(files.size() == 2);
    for (const auto& f : files) {
        CHECK(utils::audio::is_audio_file(f));
    }
}
