#pragma once

#include "core/types.h"

#include <QSet>
#include <QStringList>
#include <QVariant>

class QString;

/**
 * @brief 曲目元数据字段访问: 按 SortType 取出对应的展示值。
 *
 * 播放列表(表格列 / 排序 / 分组)与媒体库浏览共用, 避免两处各写一份映射。
 */
namespace utils::meta
{

/// @return SortType 对应的字段值; NotSorted 返回无效 QVariant
[[nodiscard]] QVariant get_value(const TrackMetaData& meta, SortType type);

/// SortType → DSL 规范属性名(如 SortType::AlbumArtist → "album_artist")
[[nodiscard]] QString property_for_sort_type(SortType type);

/// TagLib 属性键(大写, 已去分隔符, 如 "ALBUMARTIST") → DSL 属性名; 未知键返回空
[[nodiscard]] QString property_for_tag_key(const QString& key);

/// 一组 TagLib 属性键 → DSL 属性名集合(未知键忽略)
[[nodiscard]] QSet<QString> properties_for_tag_keys(const QStringList& keys);

} // namespace utils::meta
