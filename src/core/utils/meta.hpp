#pragma once

#include "core/types.h"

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

} // namespace utils::meta
