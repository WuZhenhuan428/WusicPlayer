#include "service/pending_tag_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("pending_tag_store", {"console", "gui"});
} // namespace

PendingTagStore::PendingTagStore(QString file_path) :
    file_path_(file_path.isEmpty() ? default_file_path() : std::move(file_path))
{}

QString PendingTagStore::default_file_path()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dir + QStringLiteral("/pending_writes.json");
}

void PendingTagStore::set_file_path(const QString& path)
{
    file_path_ = path;
}

bool PendingTagStore::load()
{
    items_.clear();
    QFile f(file_path_);
    if (!f.exists()) {
        return true;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        logger->warn("[PENDING] cannot open '{}'", file_path_.toStdString());
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();

    const QJsonArray arr = root.value("entries").toArray();
    for (const auto& v : arr) {
        const QJsonObject obj = v.toObject();
        PendingEdit e;
        e.path                  = obj.value("path").toString();
        e.base_size             = static_cast<qint64>(obj.value("base_size").toDouble());
        e.base_mtime            = static_cast<qint64>(obj.value("base_mtime").toDouble());
        e.origin                = obj.value("origin").toString();
        const QJsonObject delta = obj.value("delta").toObject();
        for (auto it = delta.constBegin(); it != delta.constEnd(); ++it) {
            QStringList values;
            for (const auto& item : it.value().toArray()) {
                values << item.toString();
            }
            e.delta.insert(it.key(), values);
        }
        if (!e.path.isEmpty()) {
            items_.insert(e.path, e);
        }
    }
    logger->info("[PENDING] loaded {} pending edit(s)", items_.size());
    return true;
}

bool PendingTagStore::save() const
{
    QJsonArray arr;
    for (const auto& e : items_) {
        QJsonObject obj;
        obj["path"]       = e.path;
        obj["base_size"]  = static_cast<double>(e.base_size);
        obj["base_mtime"] = static_cast<double>(e.base_mtime);
        obj["origin"]     = e.origin;

        QJsonObject delta;
        for (auto it = e.delta.constBegin(); it != e.delta.constEnd(); ++it) {
            QJsonArray values;
            for (const QString& value : it.value()) {
                values.append(value);
            }
            delta.insert(it.key(), values);
        }
        obj["delta"] = delta;
        arr.append(obj);
    }

    QJsonObject root;
    root["version"] = 1;
    root["entries"] = arr;

    const QFileInfo fi(file_path_);
    if (!QDir().mkpath(fi.absolutePath())) {
        logger->warn("[PENDING] cannot create dir '{}'", fi.absolutePath().toStdString());
        return false;
    }

    QSaveFile f(file_path_);
    if (!f.open(QIODevice::WriteOnly)) {
        logger->warn("[PENDING] cannot write '{}'", file_path_.toStdString());
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!f.commit()) {
        logger->warn("[PENDING] commit failed for '{}'", file_path_.toStdString());
        return false;
    }
    return true;
}

void PendingTagStore::upsert(const PendingEdit& edit)
{
    if (edit.path.isEmpty()) {
        return;
    }
    auto it = items_.find(edit.path);
    if (it == items_.end()) {
        items_.insert(edit.path, edit);
        return;
    }
    merge_delta(it->delta, edit.delta);
    // 基线只在首次保存时确定, 后续保存不覆盖(用于检测外部改动)
}

bool PendingTagStore::remove(const QString& normalized_path)
{
    return items_.remove(normalized_path) > 0;
}

bool PendingTagStore::contains(const QString& normalized_path) const
{
    return items_.contains(normalized_path);
}

PendingEdit PendingTagStore::find(const QString& normalized_path) const
{
    return items_.value(normalized_path);
}

QVector<PendingEdit> PendingTagStore::entries() const
{
    QVector<PendingEdit> out;
    out.reserve(items_.size());
    for (const auto& e : items_) {
        out.append(e);
    }
    return out;
}

void PendingTagStore::clear()
{
    items_.clear();
}

void PendingTagStore::merge_delta(QMap<QString, QStringList>& target,
                                  const QMap<QString, QStringList>& incoming)
{
    for (auto it = incoming.constBegin(); it != incoming.constEnd(); ++it) {
        target.insert(it.key(), it.value());
    }
}
