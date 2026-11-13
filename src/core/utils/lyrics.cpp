#include "core/utils/lyrics.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace utils::lyrics
{

QString sidecar_path_for(const QString& audio_path)
{
    if (audio_path.isEmpty()) {
        return {};
    }
    const QFileInfo info(audio_path);
    return info.absolutePath() + QLatin1Char('/') + info.completeBaseName() +
           QStringLiteral(".lrc");
}

SavePlan plan_save(LyricsSource source, const QString& audio_path, const QString& source_path)
{
    SavePlan plan;
    switch (source) {
    case LyricsSource::Tag:
        if (audio_path.isEmpty()) {
            plan.target = SavePlan::Target::None;
            return plan;
        }
        plan.target = SavePlan::Target::Tag;
        return plan;
    case LyricsSource::Sidecar:
    case LyricsSource::External:
        plan.file_path  = source_path.isEmpty() ? sidecar_path_for(audio_path) : source_path;
        plan.create_new = !QFileInfo::exists(plan.file_path);
        plan.target = plan.file_path.isEmpty() ? SavePlan::Target::None : SavePlan::Target::File;
        return plan;
    case LyricsSource::None:
        // 尚无歌词: 新建 sidecar, 不改动音频文件
        plan.file_path  = sidecar_path_for(audio_path);
        plan.create_new = true;
        plan.target = plan.file_path.isEmpty() ? SavePlan::Target::None : SavePlan::Target::File;
        return plan;
    }
    return plan;
}

bool write_text_file(const QString& path, const QString& text)
{
    if (path.isEmpty()) {
        return false;
    }
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        return false;
    }
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = text.toUtf8();
    const bool ok          = (out.write(bytes) == bytes.size());
    out.close();
    return ok;
}

} // namespace utils::lyrics
