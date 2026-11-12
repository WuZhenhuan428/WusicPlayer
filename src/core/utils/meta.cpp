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

} // namespace utils::meta
