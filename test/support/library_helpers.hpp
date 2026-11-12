#pragma once

#include "model/library/library_manager.h"
#include "support/helpers.hpp"

#include <QEventLoop>
#include <QTimer>

#include <functional>

/**
 * @brief 音乐库测试工具:触发一轮扫描并等待其结束。
 */
namespace test_support
{
// trigger 自身应发起一轮扫描;超时保护避免用例挂死
inline bool scan_and_wait(LibraryManager& mgr, const std::function<void()>& trigger,
                          int timeout_ms = 5000)
{
    QEventLoop loop;
    bool finished   = false;
    const auto conn = QObject::connect(&mgr, &LibraryManager::sgn_scan_finished, &loop, [&]() {
        finished = true;
        loop.quit();
    });
    QTimer::singleShot(timeout_ms, &loop, &QEventLoop::quit);
    trigger();
    loop.exec();
    QObject::disconnect(conn);
    return finished;
}
} // namespace test_support
