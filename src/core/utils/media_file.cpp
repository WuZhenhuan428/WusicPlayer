#include "core/utils/media_file.hpp"

#include "core/utils/audio.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

#include <cerrno>
#include <cstdio>
#include <cstring>

extern "C" {
#include <libavformat/avformat.h>
}

#if defined(Q_OS_WIN)
#    include <windows.h>
#else
#    include <fcntl.h>
#    include <unistd.h>
#endif

namespace utils::media_file
{
namespace
{

#if defined(Q_OS_WIN)
bool atomic_replace(const QString& from, const QString& to, QString* error)
{
    const auto* src = reinterpret_cast<const wchar_t*>(from.utf16());
    const auto* dst = reinterpret_cast<const wchar_t*>(to.utf16());
    if (MoveFileExW(src, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
        return true;
    }
    if (error != nullptr) {
        *error = QStringLiteral("rename failed (error %1)").arg(static_cast<int>(GetLastError()));
    }
    return false;
}

void sync_file(const QString& path)
{
    const auto* raw = reinterpret_cast<const wchar_t*>(path.utf16());
    HANDLE h = CreateFileW(raw, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    (void)FlushFileBuffers(h);
    CloseHandle(h);
}

void sync_dir(const QString& dir)
{
    Q_UNUSED(dir)
}
#else
bool atomic_replace(const QString& from, const QString& to, QString* error)
{
    const QByteArray src = from.toUtf8();
    const QByteArray dst = to.toUtf8();
    if (::rename(src.constData(), dst.constData()) == 0) {
        return true;
    }
    if (error != nullptr) {
        *error = QStringLiteral("rename failed: %1").arg(QString::fromLocal8Bit(strerror(errno)));
    }
    return false;
}

bool fsync_path(const QString& path, int flags)
{
    const QByteArray raw = path.toUtf8();
    const int fd         = ::open(raw.constData(), flags);
    if (fd < 0) {
        return false;
    }
    const bool ok = (::fsync(fd) == 0);
    ::close(fd);
    return ok;
}

void sync_file(const QString& path)
{
    (void)fsync_path(path, O_RDONLY);
}

void sync_dir(const QString& dir)
{
    (void)fsync_path(dir, O_RDONLY);
}
#endif

} // namespace

QString staging_path_for(const QString& path)
{
    const QFileInfo fi(path);
    const QString suffix = fi.suffix();
    const QString name   = QLatin1Char('.') + fi.completeBaseName() +
                           QString::fromLatin1(kStagingMarker) +
                           (suffix.isEmpty() ? QString() : QLatin1Char('.') + suffix);
    return fi.absolutePath() + QLatin1Char('/') + name;
}

bool is_staging_path(const QString& path)
{
    return QFileInfo(path).fileName().contains(QString::fromLatin1(kStagingMarker));
}

bool preflight_write(const QString& path, QString* error)
{
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        if (error != nullptr) {
            *error = QStringLiteral("file does not exist");
        }
        return false;
    }
    if (!fi.isReadable()) {
        if (error != nullptr) {
            *error = QStringLiteral("file is not readable");
        }
        return false;
    }
    const QFileInfo dir_info(fi.absolutePath());
    if (!dir_info.isWritable()) {
        if (error != nullptr) {
            *error = QStringLiteral("directory is not writable");
        }
        return false;
    }
    // staging 是同设备的新文件: 需要 1× 文件大小的可用空间
    const QStorageInfo storage(fi.absolutePath());
    if (storage.isValid() && storage.isReady()) {
        constexpr qint64 kReserve = 1LL << 20; // 1 MiB 余量
        if (storage.bytesAvailable() < fi.size() + kReserve) {
            if (error != nullptr) {
                *error = QStringLiteral("not enough free disk space");
            }
            return false;
        }
    }
    return true;
}

namespace
{
/// 容器探测的最低置信度: FFmpeg 对随机数据会以极低分误判(如 score=1),
/// 必须设阈值, 否则"dummy 文本"会被当成 flac。
constexpr int kMinProbeScore = 25;
} // namespace

bool probe_audio_container(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray head = f.read(64 * 1024);
    if (head.isEmpty()) {
        return false;
    }

    const QByteArray raw = path.toUtf8();
    AVProbeData probe{};
    probe.buf      = reinterpret_cast<unsigned char*>(const_cast<char*>(head.constData()));
    probe.buf_size = static_cast<int>(head.size());
    probe.filename = raw.constData();

    int score      = 0;
    const AVInputFormat* fmt = av_probe_input_format3(&probe, 1, &score);
    f.close();
    if (fmt == nullptr || score < kMinProbeScore) {
        return false;
    }

    AVFormatContext* ctx = avformat_alloc_context();
    if (ctx == nullptr) {
        return false;
    }
    if (avformat_open_input(&ctx, raw.constData(), nullptr, nullptr) < 0) {
        return false;
    }
    bool has_audio = false;
    for (unsigned int i = 0; i < ctx->nb_streams; ++i) {
        if (ctx->streams[i]->codecpar != nullptr &&
            ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            has_audio = true;
            break;
        }
    }
    avformat_close_input(&ctx);
    return has_audio;
}

bool looks_like_non_audio(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return false; // 读不到 → 不能定论
    }
    if (f.size() == 0) {
        return true;
    }
    const QByteArray head = f.read(16);
    f.close();
    if (head.isEmpty()) {
        return false;
    }

    auto starts_with = [&head](const char* magic, int len) {
        return head.size() >= len && std::memcmp(head.constData(), magic, len) == 0;
    };

    if (starts_with("\x89PNG", 4)) { // PNG
        return true;
    }
    if (starts_with("\xFF\xD8\xFF", 3)) { // JPEG
        return true;
    }
    if (starts_with("GIF87a", 6) || starts_with("GIF89a", 6)) {
        return true;
    }
    if (starts_with("%PDF", 4)) {
        return true;
    }
    if (starts_with("PK\x03\x04", 4)) { // ZIP(含 docx/epub 等)
        return true;
    }
    const QByteArray lower = head.toLower();
    for (const char* tag : {"<html", "<?xml", "<!doctype"}) {
        if (lower.startsWith(tag)) {
            return true;
        }
    }
    return false;
}

bool commit_delta(const QString& path, const QMap<QString, QStringList>& delta, QString* error)
{
    const QString staging = staging_path_for(path);
    if (is_staging_path(path)) {
        // 防御: 绝不对 staging 自身做提交
        if (error != nullptr) {
            *error = QStringLiteral("refusing to commit a staging file");
        }
        return false;
    }

    QFile::remove(staging);
    if (!QFile::copy(path, staging)) {
        if (error != nullptr) {
            *error = QStringLiteral("failed to create staging copy");
        }
        return false;
    }

    if (!delta.isEmpty() && !utils::audio::taglib_writeback(staging, delta)) {
        QFile::remove(staging);
        if (error != nullptr) {
            *error = QStringLiteral("failed to apply tag changes");
        }
        return false;
    }

    sync_file(staging);

    if (!probe_audio_container(staging)) {
        QFile::remove(staging);
        if (error != nullptr) {
            *error = QStringLiteral("written file is not a readable audio container");
        }
        return false;
    }

    if (!atomic_replace(staging, path, error)) {
        QFile::remove(staging);
        return false;
    }
    sync_dir(QFileInfo(path).absolutePath());
    return true;
}

int sweep_staging(const QStringList& dirs)
{
    int removed = 0;
    const QStringList filters{QStringLiteral("*")};
    for (const QString& dir : dirs) {
        const QDir d(dir);
        if (!d.exists()) {
            continue;
        }
        const auto entries =
            d.entryList(filters, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QString& name : entries) {
            if (!is_staging_path(name)) {
                continue;
            }
            if (QFile::remove(d.filePath(name))) {
                ++removed;
            }
        }
    }
    return removed;
}

} // namespace utils::media_file
