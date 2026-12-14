#pragma once

#include "core/utils/path.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QTimer>

#include <functional>

/**
 * @brief 测试公共工具:路径规范化、临时音频文件、事件循环等待。
 */
namespace test_support
{
inline QString norm(const QString& path)
{
    return utils::path::normalize_path(path);
}

/**
 * @brief 测试临时目录: 放在仓库内的 temp/ 下, 不写入用户目录。
 *
 * 路径: <source>/temp/<test-exe>/<name>。每次调用先清空再创建, 供需要创建
 * 播放列表缓存等原本位于系统路径(AppDataLocation)文件的测试使用。
 */
inline QString temp_path(const QString& name)
{
    const QString root = QString::fromUtf8(WUSIC_SOURCE_DIR) + QStringLiteral("/temp/") +
                         QFileInfo(QCoreApplication::applicationFilePath()).baseName();
    const QString dir  = root + QLatin1Char('/') + name;
    QDir(dir).removeRecursively();
    QDir().mkpath(dir);
    return dir;
}

/// 播放列表缓存目录(位于仓库 temp/ 下, 通过 PlaylistRepo/PlaylistManager 的构造参数注入)
inline QString playlist_cache_dir(const QString& name)
{
    return temp_path(QStringLiteral("playlists_") + name);
}

// 在 dir 下创建扩展名受支持的假音频文件(内容固定, 无需真实标签)
inline QString make_audio_file(const QString& dir, const QString& name)
{
    QDir().mkpath(dir);
    const QString path = dir + QLatin1Char('/') + name;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write("dummy audio data");
        f.close();
    }
    return path;
}

// 轮询等待条件成立(处理跨线程/异步扫描结果)
inline bool wait_until(const std::function<bool()>& pred, int timeout_ms = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!pred() && timer.elapsed() < timeout_ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return pred();
}
} // namespace test_support
