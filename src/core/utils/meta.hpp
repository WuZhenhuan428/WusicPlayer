#pragma once

#include "core/types.h"

#include <QSet>
#include <QStringList>
#include <QStringView>
#include <QVariant>
#include <QVector>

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

// ==============================================================
// 基于 TrackMetaData 的 pattern: 解析(校验) + 格式化
// 仅实现属性替换, 不支持条件/函数等动态求值
// ==============================================================

/**
 * @brief 一个 pattern 片段: 字面量, 或已校验通过的属性占位符。
 */
struct PatternSegment
{
    bool is_property = false;
    QString text; // is_property 时是规范属性名(小写), 否则是原样输出的字面量
};

/*
可用属性 = TrackMetaData 的文本字段(见 meta.cpp 的字段表)。
替代反射枚举的原因: GCC 16 的 std::meta::nonstatic_data_members_of() 返回堆分配的
vector, 无法在常量表达式中枚举成员(`template for` 因此不可用), 且 Clang/MSVC 尚未
支持 `template for`; 显式字段表在所有支持的编译器上行为一致, 并便于维护别名。
*/

/**
 * @brief 解析后的 pattern。
 *
 * - `segments`: 顺序排列的字面量/属性片段(相邻字面量已合并)
 * - `unknown_properties`: 未识别的占位符名称(按字面量原样输出, 供 UI 提示)
 */
struct ParsedPattern
{
    QVector<PatternSegment> segments;
    QStringList unknown_properties;

    [[nodiscard]] bool has_properties() const;
    /// 引用到的规范属性名(去重, 保持出现顺序)
    [[nodiscard]] QStringList property_names() const;
};

/**
 * @brief 解析用户输入的 pattern(不抛异常, 任何输入都能得到可格式化的结果)。
 *
 * 语法:
 * - `${属性名}` → 属性值; 属性名大小写不敏感, 支持少量别名
 *   (`duration`→`duration_s`, `track`→`track_number`, `disc`→`disc_number`,
 *    `albumartist`→`album_artist`, `path`→`filepath`)
 * - 其余内容原样保留(包括空格); 未闭合的 `${` 与无法识别的属性按字面量输出
 * - `$$` 转义为字面量 `$`(因此 `$${title}` 输出 `${title}`)
 */
[[nodiscard]] ParsedPattern parse_pattern(QStringView pattern);

/**
 * @brief 用元数据格式化已解析的 pattern。
 *
 * 兜底: `title` 为空时取文件名; 其余属性为空时输出空串。
 */
[[nodiscard]] QString format_pattern(const ParsedPattern& pattern, const TrackMetaData& meta);

/// 解析 + 格式化的便捷入口(适合一次性格式化)。
[[nodiscard]] QString format_pattern(QStringView pattern, const TrackMetaData& meta);

/// 可用的属性名(规范名 + 别名), 按字母序; 用于设置界面的提示/补全
[[nodiscard]] QStringList pattern_property_names();

/// 属性名规范化(大小写不敏感 + 别名); 未识别返回空
[[nodiscard]] QString canonical_property_name(const QString& name);

/**
 * @brief 单位数(字符串)入口: 解析并格式化。
 *
 * 例: `"${title} - ${album} ${undefined_prop}"` → `"<标题> - <专辑> ${undefined_prop}"`
 */
[[nodiscard]] std::string parse_pattern(const TrackMetaData& meta, const std::string& pattern);

} // namespace utils::meta
