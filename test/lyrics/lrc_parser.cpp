#include "core/lyrics/lrc_parser.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("LrcParser: 解析词同步歌词并转换为行同步", "[lyrics][lrc_parser]")
{
    LrcParser parser;

    const std::string word_sync_lrc = "[ti:Demo]\n"
                                      "[ar:Tester]\n"
                                      "[00:00.00]你[00:00.50]好\n"
                                      "[00:01.00]世[00:01.50]界\n";

    REQUIRE(parser.parse_string(word_sync_lrc));

    const LrcParser::LrcFile& parsed = parser.get_data();
    CHECK(parsed.metadata.title == "Demo");
    CHECK(parsed.metadata.artist == "Tester");
    CHECK(parsed.type == LrcParser::LrcType::WordSync);
    CHECK(parsed.lyrics.size() == 4);

    const LrcParser::LrcFile line_sync = LrcParser::word_to_line(parsed);
    CHECK(line_sync.type == LrcParser::LrcType::LineSync);
    CHECK(line_sync.lyrics.size() == 2);
    CHECK(line_sync.lyrics[0].time_ms == 0);
    CHECK(line_sync.lyrics[0].text == "你好\n");
    CHECK(line_sync.lyrics[1].time_ms == 1000);
    CHECK(line_sync.lyrics[1].text == "世界\n");

    const LrcParser::LrcFile utf8_copy = LrcParser::convert_encoding(parsed, "UTF-8");
    CHECK(utf8_copy.lyrics.size() == parsed.lyrics.size());
    CHECK(utf8_copy.metadata.title == parsed.metadata.title);
}
