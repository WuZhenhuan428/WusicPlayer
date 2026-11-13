#include "core/utils/meta.hpp"

#include "string.hpp"

#include <QVector>
#include <algorithm>
#include <format>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <QFileInfo>
#include <QHash>
#include <QString>

namespace utils::meta
{

QVariant get_value(const TrackMetaData& meta, SortType type)
{
    static const QHash<SortType, QString TrackMetaData::*> str_map{
        {SortType::Album, &TrackMetaData::album},
        {SortType::AlbumArtist, &TrackMetaData::album_artist},
        {SortType::Artist, &TrackMetaData::artist},
        {SortType::Composer, &TrackMetaData::composer},
        {SortType::Directory, &TrackMetaData::filepath},
        {SortType::Filename, &TrackMetaData::filename},
        {SortType::Genre, &TrackMetaData::genre},
        {SortType::Title, &TrackMetaData::title},
    };

    static const QHash<SortType, int TrackMetaData::*> int_map{
        {SortType::Bitrate, &TrackMetaData::bitrate},
        {SortType::DiscNumber, &TrackMetaData::disc_number},
        {SortType::Duration, &TrackMetaData::duration_s},
        {SortType::TrackNumber, &TrackMetaData::track_number},
        {SortType::Year, &TrackMetaData::year},
    };

    if (type == SortType::NotSorted) {
        return {};
    }
    if (type == SortType::Directory) {
        return QFileInfo(meta.filepath).absolutePath();
    }

    if (str_map.contains(type)) {
        return meta.*str_map.value(type);
    }
    if (int_map.contains(type)) {
        return meta.*int_map.value(type);
    }
    return {};
}

QString property_for_sort_type(SortType type)
{
    static const QHash<SortType, QString> map{
        {SortType::Album, QStringLiteral("album")},
        {SortType::AlbumArtist, QStringLiteral("album_artist")},
        {SortType::Artist, QStringLiteral("artist")},
        {SortType::Bitrate, QStringLiteral("bitrate")},
        {SortType::Composer, QStringLiteral("composer")},
        {SortType::Directory, QStringLiteral("directory")},
        {SortType::DiscNumber, QStringLiteral("disc")},
        {SortType::Duration, QStringLiteral("duration")},
        {SortType::Filename, QStringLiteral("filename")},
        {SortType::Genre, QStringLiteral("genre")},
        {SortType::Title, QStringLiteral("title")},
        {SortType::TrackNumber, QStringLiteral("track")},
        {SortType::Year, QStringLiteral("year")},
    };
    return map.value(type);
}

QString property_for_tag_key(const QString& key)
{
    static const QHash<QString, QString> map{
        {QStringLiteral("TITLE"), QStringLiteral("title")},
        {QStringLiteral("ARTIST"), QStringLiteral("artist")},
        {QStringLiteral("ALBUM"), QStringLiteral("album")},
        {QStringLiteral("ALBUMARTIST"), QStringLiteral("album_artist")},
        {QStringLiteral("GENRE"), QStringLiteral("genre")},
        {QStringLiteral("COMPOSER"), QStringLiteral("composer")},
        {QStringLiteral("DATE"), QStringLiteral("year")},
        {QStringLiteral("YEAR"), QStringLiteral("year")},
        {QStringLiteral("TRACKNUMBER"), QStringLiteral("track")},
        {QStringLiteral("TRACK"), QStringLiteral("track")},
        {QStringLiteral("DISCNUMBER"), QStringLiteral("disc")},
        {QStringLiteral("DISC"), QStringLiteral("disc")},
        {QStringLiteral("LYRICS"), QStringLiteral("lyrics")},
        {QStringLiteral("COMMENT"), QStringLiteral("comment")},
        {QStringLiteral("ENCODER"), QStringLiteral("encoder")},
        {QStringLiteral("LENGTH"), QStringLiteral("duration")},
        {QStringLiteral("DURATION"), QStringLiteral("duration")},
        {QStringLiteral("BITRATE"), QStringLiteral("bitrate")},
        {QStringLiteral("PATH"), QStringLiteral("filepath")},
    };
    return map.value(key);
}

QSet<QString> properties_for_tag_keys(const QStringList& keys)
{
    QSet<QString> out;
    for (const QString& key : keys) {
        const QString prop = property_for_tag_key(key);
        if (!prop.isEmpty()) {
            out.insert(prop);
        }
    }
    return out;
}

namespace
{

/// 规范化属性名: 大小写不敏感, 忽略下划线/连字符/空格
QString normalize_property_name(const QString& name)
{
    QString out;
    out.reserve(name.size());
    for (const QChar ch : name) {
        if (ch == QLatin1Char('_') || ch == QLatin1Char('-') || ch == QLatin1Char(' ')) {
            continue;
        }
        out.append(ch.toLower());
    }
    return out;
}

/**
 * @brief 可参与 pattern 的字段表(与 TrackMetaData 的文本字段一一对应)。
 *
 * 用显式表而非反射枚举: GCC 16 的 std::meta::nonstatic_data_members_of() 结果无法在
 * 常量表达式中使用(`template for` 因此不可用), Clang/MSVC 亦不支持 `template for`。
 * 表中缺字段时 `test/utils/meta.cpp` 会通过"字段齐备性"用例发现。
 */
struct FieldEntry
{
    const char* name; // 规范属性名(即 TrackMetaData 的成员名)
    QString (*get)(const TrackMetaData&);
};

const QVector<FieldEntry>& fields()
{
    static const QVector<FieldEntry> table = {
        {"album", [](const TrackMetaData& m) { return m.album; }},
        {"album_artist", [](const TrackMetaData& m) { return m.album_artist; }},
        {"artist", [](const TrackMetaData& m) { return m.artist; }},
        {"bitrate", [](const TrackMetaData& m) { return QString::number(m.bitrate); }},
        {"comment", [](const TrackMetaData& m) { return m.comment; }},
        {"composer", [](const TrackMetaData& m) { return m.composer; }},
        {"date", [](const TrackMetaData& m) { return m.date; }},
        {"disc_number", [](const TrackMetaData& m) { return QString::number(m.disc_number); }},
        {"disc_total", [](const TrackMetaData& m) { return QString::number(m.disc_total); }},
        {"duration_s", [](const TrackMetaData& m) { return QString::number(m.duration_s); }},
        {"encoder", [](const TrackMetaData& m) { return m.encoder; }},
        {"filepath", [](const TrackMetaData& m) { return m.filepath; }},
        {"filename", [](const TrackMetaData& m) { return m.filename; }},
        {"genre", [](const TrackMetaData& m) { return m.genre; }},
        {"lyrics", [](const TrackMetaData& m) { return m.lyrics; }},
        {"start_at", [](const TrackMetaData& m) { return QString::number(m.start_at); }},
        {"title", [](const TrackMetaData& m) { return m.title; }},
        {"track_number", [](const TrackMetaData& m) { return QString::number(m.track_number); }},
        {"year", [](const TrackMetaData& m) { return QString::number(m.year); }},
        {"unreadable_reason", [](const TrackMetaData& m) { return m.unreadable_reason; }},
        {"is_valid",
         [](const TrackMetaData& m) {
             return m.is_valid ? QStringLiteral("true") : QStringLiteral("false");
         }},
    };
    return table;
}

/// 规范名 → 取值函数
const QHash<QString, QString (*)(const TrackMetaData&)>& field_getters()
{
    static const QHash<QString, QString (*)(const TrackMetaData&)> map = [] {
        QHash<QString, QString (*)(const TrackMetaData&)> out;
        for (const FieldEntry& entry : fields()) {
            out.insert(QString::fromLatin1(entry.name), entry.get);
        }
        return out;
    }();
    return map;
}

/// 用户友好别名(与 docs/DSL.md 的属性名保持一致): 别名 → 规范名
const QVector<QPair<QString, QString>>& alias_pairs()
{
    static const QVector<QPair<QString, QString>> aliases = {
        {QStringLiteral("duration"), QStringLiteral("duration_s")},
        {QStringLiteral("length"), QStringLiteral("duration_s")},
        {QStringLiteral("track"), QStringLiteral("track_number")},
        {QStringLiteral("tracknumber"), QStringLiteral("track_number")},
        {QStringLiteral("disc"), QStringLiteral("disc_number")},
        {QStringLiteral("discnumber"), QStringLiteral("disc_number")},
        {QStringLiteral("path"), QStringLiteral("filepath")},
        {QStringLiteral("file"), QStringLiteral("filename")},
        {QStringLiteral("albumartist"), QStringLiteral("album_artist")},
    };
    return aliases;
}

/// 规范化名(含别名) → 规范属性名
const QHash<QString, QString>& canonical_map()
{
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> out;
        for (const FieldEntry& entry : fields()) {
            const QString name = QString::fromLatin1(entry.name);
            out.insert(normalize_property_name(name), name);
        }
        for (const auto& [alias, target] : alias_pairs()) {
            out.insert(normalize_property_name(alias), target);
        }
        return out;
    }();
    return map;
}

QString property_text(const TrackMetaData& meta, const QString& canonical)
{
    const auto getter = field_getters().value(canonical);
    QString text      = (getter != nullptr) ? getter(meta) : QString();

    // 兜底: 没有标题时显示文件名; 其余属性为空即输出空串
    if (canonical == QLatin1String("title") && text.isEmpty()) {
        text = meta.filename;
        if (text.isEmpty() && !meta.filepath.isEmpty()) {
            text = QFileInfo(meta.filepath).fileName();
        }
    }
    return text;
}

void append_literal(QVector<PatternSegment>& segments, const QString& text)
{
    if (text.isEmpty()) {
        return;
    }
    if (!segments.isEmpty() && !segments.last().is_property) {
        segments.last().text += text; // 合并相邻字面量
        return;
    }
    segments.append(PatternSegment{false, text});
}

} // namespace

bool ParsedPattern::has_properties() const
{
    return std::ranges::any_of(segments, [](const PatternSegment& s) { return s.is_property; });
}

QStringList ParsedPattern::property_names() const
{
    QStringList out;
    for (const PatternSegment& segment : segments) {
        if (segment.is_property && !out.contains(segment.text)) {
            out << segment.text;
        }
    }
    return out;
}

QString canonical_property_name(const QString& name)
{
    return canonical_map().value(normalize_property_name(name));
}

QStringList pattern_property_names()
{
    QStringList out;
    for (const FieldEntry& entry : fields()) {
        out << QString::fromLatin1(entry.name);
    }
    for (const auto& [alias, target] : alias_pairs()) {
        out << alias; // 别名同样可用, 一并列出便于补全
    }
    out.removeDuplicates();
    out.sort();
    return out;
}

ParsedPattern parse_pattern(QStringView pattern)
{
    ParsedPattern parsed;
    QString literal;
    qsizetype i          = 0;
    const qsizetype size = pattern.size();

    while (i < size) {
        const QChar ch = pattern.at(i);
        if (ch == QLatin1Char('$') && i + 1 < size && pattern.at(i + 1) == QLatin1Char('$')) {
            literal.append(QLatin1Char('$')); // $$ → 字面量 $
            i += 2;
            continue;
        }
        if (ch == QLatin1Char('$') && i + 1 < size && pattern.at(i + 1) == QLatin1Char('{')) {
            const qsizetype close = pattern.indexOf(QLatin1Char('}'), i + 2);
            if (close < 0) {
                literal.append(pattern.mid(i)); // 未闭合: 原样输出
                i = size;
                break;
            }
            const QString raw_name  = pattern.mid(i + 2, close - i - 2).toString();
            const QString canonical = canonical_property_name(raw_name);
            if (canonical.isEmpty()) {
                // 未知属性: 按字面量输出, 并记录以便 UI 提示
                if (!parsed.unknown_properties.contains(raw_name)) {
                    parsed.unknown_properties << raw_name;
                }
                literal.append(pattern.mid(i, close - i + 1));
            } else {
                append_literal(parsed.segments, literal);
                literal.clear();
                parsed.segments.append(PatternSegment{true, canonical});
            }
            i = close + 1;
            continue;
        }
        literal.append(ch);
        ++i;
    }
    append_literal(parsed.segments, literal);
    return parsed;
}

QString format_pattern(const ParsedPattern& pattern, const TrackMetaData& meta)
{
    QString out;
    out.reserve(64);
    for (const PatternSegment& segment : pattern.segments) {
        if (segment.is_property) {
            out += property_text(meta, segment.text);
        } else {
            out += segment.text;
        }
    }
    return out;
}

QString format_pattern(QStringView pattern, const TrackMetaData& meta)
{
    return format_pattern(parse_pattern(pattern), meta);
}

std::string parse_pattern(const TrackMetaData& meta, std::string pattern)
{
    const QString text    = QString::fromStdString(pattern);
    // 历史入口: 首尾空白来自误输入, 先裁剪再格式化
    const QString trimmed = text.trimmed();
    return format_pattern(QStringView(trimmed), meta).toStdString();
}

} // namespace utils::meta
