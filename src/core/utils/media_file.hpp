#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

namespace utils::media_file
{

/// staging 后缀标记: 用于命名识别与扫描/拖拽排除
inline constexpr auto kStagingMarker = ".wusic-edit";

/**
 * @brief 提交窗口使用的临时文件路径: 与原文件**同目录**、保留原扩展名。
 *
 * 例: /music/a.flac → /music/.a.wusic-edit.flac
 * 必须同目录: 只有同设备的 rename 才是原子的。
 */
[[nodiscard]] QString staging_path_for(const QString& path);

/// 是否是 staging 文件(按名字识别; staging 本身是合法音频, 不能靠内容排除)
[[nodiscard]] bool is_staging_path(const QString& path);

/**
 * @brief 提交前的轻量预检: 存在/可读/目录可写/空间足够。
 * @param error 失败原因(可为空)
 */
bool preflight_write(const QString& path, QString* error);

/**
 * @brief 原子提交 delta: 复制 → 在副本上应用 → fsync → 校验 → rename 覆盖原文件。
 *
 * 失败时清理 staging, 原文件保持字节不变。
 */
bool commit_delta(const QString& path, const QMap<QString, QStringList>& delta, QString* error);

/// 用 FFmpeg 探测能否打开且含音频流(与播放端同一判据)
[[nodiscard]] bool probe_audio_container(const QString& path);

/**
 * @brief 是否"明确不是音频"(magic 负向判定)。
 *
 * 只拒绝确定的非音频签名(空文件 / PNG / JPEG / GIF / PDF / ZIP / HTML / XML),
 * 因为正向白名单会被 ID3v2、MP4 ftyp、ADTS 等误杀;无法定论时返回 false,
 * 交由上层记为 Unreadable(保留条目)而不是丢弃。
 */
[[nodiscard]] bool looks_like_non_audio(const QString& path);

/// 清扫给定目录**直接子项**中的 staging 残留; 返回删除数量
int sweep_staging(const QStringList& dirs);

} // namespace utils::media_file
