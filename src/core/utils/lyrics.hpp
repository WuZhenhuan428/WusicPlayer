#pragma once

#include "core/types.h"

#include <QString>

/**
 * @brief 歌词来源相关的纯逻辑: 决定"编辑歌词后保存到哪里"。
 *
 * 与 UI 无关, 便于单测; 视图层只负责执行计划。
 */
namespace utils::lyrics
{

/// 与音频同目录同名的 .lrc 路径(不检查是否存在)
[[nodiscard]] QString sidecar_path_for(const QString& audio_path);

struct SavePlan
{
    enum class Target
    {
        None, // 无处可写(缺少音频路径等)
        Tag,  // 写回音频标签
        File, // 写歌词文件
    };

    Target target = Target::None;
    QString file_path;       // Target::File 时有效
    bool create_new = false; // 目标文件原本不存在(需要新建)
};

/**
 * @brief 根据来源生成保存计划。
 *
 * - `Tag` → 写回标签
 * - `Sidecar` / `External` → 写回原来的歌词文件
 * - `None`(尚无歌词) → 新建同目录 sidecar, 不触碰音频文件
 */
[[nodiscard]] SavePlan plan_save(LyricsSource source, const QString& audio_path,
                                 const QString& source_path);

/// 把歌词文本写入文件(必要时创建父目录); 失败返回 false
bool write_text_file(const QString& path, const QString& text);

} // namespace utils::lyrics
