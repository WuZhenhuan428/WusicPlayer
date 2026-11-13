#include "core/utils/meta.hpp"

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

} // namespace utils::meta
