#include "core/utils/file.hpp"

#include <QFileDevice>
#include <QFileInfo>
#include <QSaveFile>

#if defined(Q_OS_WIN)
#    include <io.h>
#else
#    include <fcntl.h>
#    include <unistd.h>
#endif

namespace
{
#if defined(Q_OS_WIN)
bool sync_file_handle(QFileDevice& file)
{
    return file.handle() >= 0 && ::_commit(file.handle()) == 0;
}

void sync_parent_dir(const QString& file_path)
{
    Q_UNUSED(file_path)
}
#else
bool sync_file_handle(QFileDevice& file)
{
    return file.handle() >= 0 && ::fsync(file.handle()) == 0;
}

void sync_parent_dir(const QString& file_path)
{
    const QByteArray dir = QFileInfo(file_path).absolutePath().toUtf8();
    const int fd         = ::open(dir.constData(), O_RDONLY | O_DIRECTORY);
    if (fd < 0) {
        return;
    }
    (void)::fsync(fd);
    ::close(fd);
}
#endif

} // namespace

namespace utils::file
{

std::expected<void, QString> write_atomic(const QString& path, const QByteArray& data)
{
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        return std::unexpected(file.errorString());
    }
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return std::unexpected(QStringLiteral("failed to write data"));
    }
    if (!file.flush()) {
        file.cancelWriting();
        return std::unexpected(file.errorString());
    }
    // 某些文件系统/环境下拿不到句柄或 fsync 不可用: 仍然继续原子替换
    (void)sync_file_handle(file);
    if (!file.commit()) {
        return std::unexpected(file.errorString());
    }
    sync_parent_dir(path);
    return {};
}

} // namespace utils::file
