#pragma once

#include <QByteArray>
#include <QString>

#include <expected>

namespace utils::file
{

/// @brief 原子写入文件: 同目录临时文件 -> 写入并 fsync -> 原子替换目标文件。
/// @note 中途失败/崩溃不会截断原文件; 某些文件系统上 fsync 不可用时仍继续原子替换。
/// @param path 目标文件路径
/// @param data 要写入的完整内容
/// @return 成功: void; 失败: 错误原因
[[nodiscard]] std::expected<void, QString> write_atomic(const QString& path,
                                                        const QByteArray& data);

} // namespace utils::file
