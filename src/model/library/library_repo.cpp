#include "library_repo.h"

#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("library_repo", {"console", "gui"});
} // namespace

namespace
{
/// 库 schema 版本: 2 = 增加 tracks.validity/unreadable_reason 与 FTS 索引重建
constexpr int kSchemaVersion = 2;

constexpr const char* kCreateWatchedFolders =
    "CREATE TABLE IF NOT EXISTS watched_folders (path TEXT PRIMARY KEY,"
    " missing INTEGER NOT NULL DEFAULT 0)";

constexpr const char* kCreateTracks = "CREATE TABLE IF NOT EXISTS tracks ("
                                      "  id           INTEGER PRIMARY KEY AUTOINCREMENT,"
                                      "  track_id     TEXT NOT NULL UNIQUE,"
                                      "  path         TEXT NOT NULL UNIQUE,"
                                      "  file_size    INTEGER NOT NULL DEFAULT 0,"
                                      "  mtime        INTEGER NOT NULL DEFAULT 0,"
                                      "  duration_ms  INTEGER NOT NULL DEFAULT 0,"
                                      "  missing      INTEGER NOT NULL DEFAULT 0,"
                                      "  artist       TEXT DEFAULT '',"
                                      "  title        TEXT DEFAULT '',"
                                      "  album        TEXT DEFAULT '',"
                                      "  album_artist TEXT DEFAULT '',"
                                      "  genre        TEXT DEFAULT '',"
                                      "  composer     TEXT DEFAULT '',"
                                      "  year         INTEGER DEFAULT 0,"
                                      "  track_number INTEGER DEFAULT 0,"
                                      "  disc_number  INTEGER DEFAULT 0,"
                                      "  disc_total   INTEGER DEFAULT 0,"
                                      "  bitrate      INTEGER DEFAULT 0,"
                                      "  comment      TEXT DEFAULT '',"
                                      "  lyrics       TEXT DEFAULT '',"
                                      "  encoder      TEXT DEFAULT '',"
                                      "  date         TEXT DEFAULT '',"
                                      "  validity     INTEGER NOT NULL DEFAULT 0,"
                                      "  unreadable_reason TEXT DEFAULT '')";

constexpr const char* kCreateIndexArtist =
    "CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist)";
constexpr const char* kCreateIndexTitle =
    "CREATE INDEX IF NOT EXISTS idx_tracks_title ON tracks(title)";
constexpr const char* kCreateIndexAlbum =
    "CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album)";
constexpr const char* kCreateIndexMissing =
    "CREATE INDEX IF NOT EXISTS idx_tracks_missing ON tracks(missing)";

constexpr const char* kCreateFts = "CREATE VIRTUAL TABLE IF NOT EXISTS tracks_fts USING fts5("
                                   "  title, artist, album, album_artist, genre,"
                                   "  content='tracks', content_rowid='id')";

constexpr const char* kTriggerAi =
    "CREATE TRIGGER IF NOT EXISTS tracks_ai AFTER INSERT ON tracks BEGIN"
    "  INSERT INTO tracks_fts(rowid, title, artist, album, album_artist, genre)"
    "  VALUES (new.id, new.title, new.artist, new.album, new.album_artist, new.genre);"
    "END";

constexpr const char* kTriggerAd =
    "CREATE TRIGGER IF NOT EXISTS tracks_ad AFTER DELETE ON tracks BEGIN"
    "  INSERT INTO tracks_fts(tracks_fts, rowid, title, artist, album, album_artist, genre)"
    "  VALUES ('delete', old.id, old.title, old.artist, old.album, old.album_artist, old.genre);"
    "END";

constexpr const char* kTriggerAu =
    "CREATE TRIGGER IF NOT EXISTS tracks_au AFTER UPDATE ON tracks BEGIN"
    "  INSERT INTO tracks_fts(tracks_fts, rowid, title, artist, album, album_artist, genre)"
    "  VALUES ('delete', old.id, old.title, old.artist, old.album, old.album_artist, old.genre);"
    "  INSERT INTO tracks_fts(rowid, title, artist, album, album_artist, genre)"
    "  VALUES (new.id, new.title, new.artist, new.album, new.album_artist, new.genre);"
    "END";
} // namespace

LibraryRepo::LibraryRepo(QObject* parent) : QObject(parent)
{
    static int s_conn_counter = 0;
    conn_name_                = QStringLiteral("wusic_library_%1").arg(++s_conn_counter);
}

bool LibraryRepo::open(const QString& db_path)
{
    if (open_) {
        return true;
    }
    db_ = QSqlDatabase::addDatabase("QSQLITE", conn_name_);
    db_.setDatabaseName(db_path);
    if (!db_.open()) {
        last_error_ = db_.lastError().text();
        logger->warn("[LIBRARY] cannot open database: {} {}", db_path, last_error_);
        return false;
    }
    open_ = true;
    return exec_schema();
}

void LibraryRepo::close()
{
    if (!open_) {
        return;
    }
    db_.close();
    db_ = QSqlDatabase(); // 释放连接引用后再移除
    QSqlDatabase::removeDatabase(conn_name_);
    open_ = false;
}

bool LibraryRepo::is_open() const
{
    return open_;
}

QString LibraryRepo::last_error() const
{
    return last_error_;
}

bool LibraryRepo::exec_schema()
{
    const QStringList base = {
        kCreateWatchedFolders, kCreateTracks,     kCreateIndexArtist,
        kCreateIndexTitle,     kCreateIndexAlbum, kCreateIndexMissing,
    };
    for (const auto& sql : base) {
        QSqlQuery q(db_);
        if (!q.exec(sql)) {
            last_error_ = q.lastError().text();
            logger->warn("[LIBRARY] schema exec failed: {}", last_error_);
            return false;
        }
    }
    // 旧库迁移: watched_folders 早期版本没有 missing 列
    {
        QSqlQuery info(db_);
        bool has_missing = false;
        if (info.exec("PRAGMA table_info(watched_folders)")) {
            while (info.next()) {
                if (info.value(1).toString() == QLatin1String("missing")) {
                    has_missing = true;
                    break;
                }
            }
        }
        if (!has_missing) {
            QSqlQuery alter(db_);
            if (!alter.exec("ALTER TABLE watched_folders ADD COLUMN missing INTEGER NOT NULL "
                            "DEFAULT 0")) {
                last_error_ = alter.lastError().text();
                logger->warn("[LIBRARY] schema migration failed: {}", last_error_);
                return false;
            }
        }
    }
    // 旧库迁移: tracks 早期版本没有 validity / unreadable_reason 列
    {
        QSqlQuery info(db_);
        bool has_validity = false;
        bool has_reason   = false;
        if (info.exec("PRAGMA table_info(tracks)")) {
            while (info.next()) {
                const QString column = info.value(1).toString();
                if (column == QLatin1String("validity")) {
                    has_validity = true;
                } else if (column == QLatin1String("unreadable_reason")) {
                    has_reason = true;
                }
            }
        }
        if (!has_validity) {
            QSqlQuery alter(db_);
            if (!alter.exec("ALTER TABLE tracks ADD COLUMN validity INTEGER NOT NULL DEFAULT 0")) {
                last_error_ = alter.lastError().text();
                logger->warn("[LIBRARY] validity migration failed: {}", last_error_);
                return false;
            }
        }
        if (!has_reason) {
            QSqlQuery alter(db_);
            if (!alter.exec("ALTER TABLE tracks ADD COLUMN unreadable_reason TEXT DEFAULT ''")) {
                last_error_ = alter.lastError().text();
                logger->warn("[LIBRARY] unreadable_reason migration failed: {}", last_error_);
                return false;
            }
        }
    }

    if (has_fts5()) {
        // schema 版本(用普通表记录, 比 PRAGMA user_version 便于迁移)
        {
            QSqlQuery create_meta(db_);
            if (!create_meta.exec("CREATE TABLE IF NOT EXISTS schema_meta ("
                                  " key TEXT PRIMARY KEY, value TEXT)")) {
                logger->warn("[LIBRARY] schema_meta create failed: {}",
                             create_meta.lastError().text());
            }
        }
        int schema_version = 0;
        {
            QSqlQuery v(db_);
            if (v.exec("SELECT value FROM schema_meta WHERE key='schema_version'") && v.next()) {
                schema_version = v.value(0).toInt();
            }
        }
        const bool needs_rebuild = (schema_version < kSchemaVersion);

        if (needs_rebuild) {
            // 旧库的既有行是在触发器创建之前写入的, FTS 索引与内容表不一致,
            // 之后的更新会报 SQLITE_CORRUPT_VTAB; 直接重建索引对象最稳妥。
            for (const char* drop :
                 {"DROP TRIGGER IF EXISTS tracks_ai", "DROP TRIGGER IF EXISTS tracks_ad",
                  "DROP TRIGGER IF EXISTS tracks_au", "DROP TABLE IF EXISTS tracks_fts"}) {
                QSqlQuery q(db_);
                if (!q.exec(QString::fromLatin1(drop))) {
                    logger->warn("[LIBRARY] fts drop failed: {}", q.lastError().text());
                }
            }
        }

        const QStringList fts = {kCreateFts, kTriggerAi, kTriggerAd, kTriggerAu};
        for (const auto& sql : fts) {
            QSqlQuery q(db_);
            if (!q.exec(sql)) {
                last_error_ = q.lastError().text();
                logger->warn("[LIBRARY] FTS5 setup failed: {}", last_error_);
                return false;
            }
        }

        if (needs_rebuild) {
            QSqlQuery rebuild(db_);
            if (!rebuild.exec("INSERT INTO tracks_fts(tracks_fts) VALUES('rebuild')")) {
                logger->warn("[LIBRARY] fts rebuild failed: {}", rebuild.lastError().text());
            }
            QSqlQuery bump(db_);
            bump.prepare("INSERT INTO schema_meta(key, value) VALUES('schema_version', ?)"
                         " ON CONFLICT(key) DO UPDATE SET value=excluded.value");
            bump.addBindValue(QString::number(kSchemaVersion));
            if (!bump.exec()) {
                logger->warn("[LIBRARY] schema version bump failed: {}", bump.lastError().text());
            }
        }
    } else {
        logger->warn("[LIBRARY] FTS5 not available in bundled SQLite; search disabled.");
    }
    return true;
}

bool LibraryRepo::has_fts5() const
{
    QSqlQuery q(db_);
    if (!q.exec("SELECT sqlite_compileoption_used('ENABLE_FTS5')")) {
        return false;
    }
    return q.next() && q.value(0).toInt() == 1;
}

bool LibraryRepo::add_watched_folder(const QString& path)
{
    QSqlQuery q(db_);
    q.prepare("INSERT OR IGNORE INTO watched_folders(path) VALUES (?)");
    q.addBindValue(path);
    return q.exec();
}

bool LibraryRepo::remove_watched_folder(const QString& path)
{
    QSqlQuery q(db_);
    q.prepare("DELETE FROM watched_folders WHERE path=?");
    q.addBindValue(path);
    return q.exec();
}

QStringList LibraryRepo::watched_folders() const
{
    QStringList result;
    QSqlQuery q(db_);
    if (q.exec("SELECT path FROM watched_folders ORDER BY path")) {
        while (q.next()) {
            result << q.value(0).toString();
        }
    }
    return result;
}

bool LibraryRepo::set_root_missing(const QString& path, bool missing)
{
    if (!open_) {
        return false;
    }
    QSqlQuery q(db_);
    q.prepare("UPDATE watched_folders SET missing=? WHERE path=?");
    q.addBindValue(missing ? 1 : 0);
    q.addBindValue(path);
    if (!q.exec()) {
        last_error_ = q.lastError().text();
        logger->warn("[LIBRARY] set_root_missing failed: {}", last_error_);
        return false;
    }
    return true;
}

QStringList LibraryRepo::missing_roots() const
{
    QStringList result;
    QSqlQuery q(db_);
    if (q.exec("SELECT path FROM watched_folders WHERE missing<>0 ORDER BY path")) {
        while (q.next()) {
            result << q.value(0).toString();
        }
    }
    return result;
}

bool LibraryRepo::upsert_track(const LibraryTrack& track)
{
    if (!open_) {
        return false;
    }
    QSqlQuery q(db_);
    q.prepare(
        "INSERT INTO tracks (track_id, path, file_size, mtime, duration_ms, missing,"
        "  artist, title, album, album_artist, genre, composer, year, track_number,"
        "  disc_number, disc_total, bitrate, comment, lyrics, encoder, date,"
        "  validity, unreadable_reason)"
        " VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"
        " ON CONFLICT(path) DO UPDATE SET"
        "  track_id=excluded.track_id, file_size=excluded.file_size, mtime=excluded.mtime,"
        "  duration_ms=excluded.duration_ms, missing=excluded.missing,"
        "  artist=excluded.artist, title=excluded.title, album=excluded.album,"
        "  album_artist=excluded.album_artist, genre=excluded.genre, composer=excluded.composer,"
        "  year=excluded.year, track_number=excluded.track_number,"
        "  disc_number=excluded.disc_number, disc_total=excluded.disc_total,"
        "  bitrate=excluded.bitrate, comment=excluded.comment, lyrics=excluded.lyrics,"
        "  encoder=excluded.encoder, date=excluded.date,"
        "  validity=excluded.validity, unreadable_reason=excluded.unreadable_reason");
    const auto& m = track.meta;
    q.addBindValue(track.track_id.to_string_without_brace());
    q.addBindValue(track.filepath);
    q.addBindValue(track.file_size);
    q.addBindValue(track.mtime);
    q.addBindValue(track.duration_ms);
    q.addBindValue(track.missing ? 1 : 0);
    q.addBindValue(m.artist);
    q.addBindValue(m.title);
    q.addBindValue(m.album);
    q.addBindValue(m.album_artist);
    q.addBindValue(m.genre);
    q.addBindValue(m.composer);
    q.addBindValue(m.year);
    q.addBindValue(m.track_number);
    q.addBindValue(m.disc_number);
    q.addBindValue(m.disc_total);
    q.addBindValue(m.bitrate);
    q.addBindValue(m.comment);
    q.addBindValue(m.lyrics);
    q.addBindValue(m.encoder);
    q.addBindValue(m.date);
    q.addBindValue(static_cast<int>(m.validity));
    q.addBindValue(m.unreadable_reason);
    if (!q.exec()) {
        last_error_ = q.lastError().text();
        logger->warn("[LIBRARY] upsert_track failed: {}", last_error_);
        return false;
    }
    return true;
}

bool LibraryRepo::move_track(const QString& old_path, const LibraryTrack& track)
{
    if (!open_) {
        return false;
    }
    // track_id 唯一: 必须先删除旧路径行, 否则新路径写入会与既有身份冲突
    if (!db_.transaction()) {
        last_error_ = db_.lastError().text();
        logger->warn("[LIBRARY] move_track begin failed: {}", last_error_);
        return false;
    }
    if (!remove_track(old_path) || !upsert_track(track)) {
        db_.rollback();
        return false;
    }
    if (!db_.commit()) {
        last_error_ = db_.lastError().text();
        db_.rollback();
        logger->warn("[LIBRARY] move_track commit failed: {}", last_error_);
        return false;
    }
    return true;
}

bool LibraryRepo::mark_missing(const QString& normalized_path, bool missing)
{
    QSqlQuery q(db_);
    q.prepare("UPDATE tracks SET missing=? WHERE path=?");
    q.addBindValue(missing ? 1 : 0);
    q.addBindValue(normalized_path);
    return q.exec();
}

bool LibraryRepo::remove_track(const QString& normalized_path)
{
    QSqlQuery q(db_);
    q.prepare("DELETE FROM tracks WHERE path=?");
    q.addBindValue(normalized_path);
    if (!q.exec()) {
        last_error_ = q.lastError().text();
        logger->warn("[LIBRARY] remove_track failed: {}", last_error_);
        return false;
    }
    return true;
}

bool LibraryRepo::remove_tracks(const QStringList& normalized_paths)
{
    if (!open_ || normalized_paths.isEmpty()) {
        return true;
    }
    // 全量对账可能一次清理大量失效条目: 单事务 + 复用预编译语句, 避免逐条提交的开销
    if (!db_.transaction()) {
        last_error_ = db_.lastError().text();
        logger->warn("[LIBRARY] remove_tracks begin failed: {}", last_error_);
        return false;
    }
    QSqlQuery q(db_);
    q.prepare("DELETE FROM tracks WHERE path=?");
    for (const QString& path : normalized_paths) {
        q.bindValue(0, path);
        if (!q.exec()) {
            last_error_ = q.lastError().text();
            logger->warn("[LIBRARY] remove_tracks failed: {}", last_error_);
            db_.rollback();
            return false;
        }
    }
    if (!db_.commit()) {
        last_error_ = db_.lastError().text();
        logger->warn("[LIBRARY] remove_tracks commit failed: {}", last_error_);
        db_.rollback();
        return false;
    }
    return true;
}

QVector<LibraryTrack> LibraryRepo::load_all_tracks() const
{
    QVector<LibraryTrack> result;
    QSqlQuery q(db_);
    if (!q.exec("SELECT * FROM tracks")) {
        return result;
    }
    while (q.next()) {
        result.append(row_to_track(q));
    }
    return result;
}

int LibraryRepo::track_count() const
{
    QSqlQuery q(db_);
    if (!q.exec("SELECT COUNT(*) FROM tracks")) {
        return 0;
    }
    return q.next() ? q.value(0).toInt() : 0;
}

namespace
{
// 按空白(含全角空格等)切分搜索词;QChar::isSpace 覆盖 U+3000
QStringList split_search_tokens(const QString& text)
{
    QStringList tokens;
    QString cur;
    for (const QChar& c : text) {
        if (c.isSpace()) {
            if (!cur.isEmpty()) {
                tokens.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.isEmpty()) {
        tokens.push_back(cur);
    }
    return tokens;
}
} // namespace

QVector<LibraryTrack> LibraryRepo::search(const QString& keyword,
                                          [[maybe_unused]] SearchQueryMode mode, int limit) const
{
    QVector<LibraryTrack> result;
    const QString keyword_trimmed = keyword.trimmed();
    if (keyword_trimmed.isEmpty() || !has_fts5()) {
        return result;
    }
    const QStringList tokens = split_search_tokens(keyword_trimmed);
    if (tokens.isEmpty()) {
        return result;
    }

    // 1) FTS5 前缀优先:每个 token 加 * 并 AND(unicode61 下 CJK 连续为单 token,前缀命中开头)
    QStringList prefix_terms;
    for (const QString& tok : tokens) {
        QString e = tok;
        e.replace('"', "\"\"");
        prefix_terms.push_back(QStringLiteral("\"%1\"*").arg(e));
    }
    QSqlQuery q(db_);
    q.prepare("SELECT t.* FROM tracks_fts f JOIN tracks t ON t.id = f.rowid"
              " WHERE tracks_fts MATCH ? ORDER BY bm25(tracks_fts) LIMIT ?");
    q.addBindValue(prefix_terms.join(QLatin1Char(' ')));
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) {
            result.append(row_to_track(q));
        }
    }
    // FTS5 命中即返回(前缀已满足多数场景)
    if (!result.isEmpty()) {
        return result;
    }

    // 2) LIKE 子串兜底:每个 token 在任一文本列子串命中(token 间 AND,列间 OR)
    QStringList where_clauses;
    QStringList like_binds;
    for (const QString& tok : tokens) {
        QString like = tok;
        like.replace('\\', "\\\\").replace('%', "\\%").replace('_', "\\_");
        const QString pattern = QStringLiteral("%%1%").arg(like);
        QStringList col_clauses;
        for (const char* col : {"title", "artist", "album", "album_artist", "genre"}) {
            col_clauses.push_back(QStringLiteral("%1 LIKE ? ESCAPE '\\'").arg(col));
            like_binds.push_back(pattern);
        }
        where_clauses.push_back(QStringLiteral("(%1)").arg(col_clauses.join(" OR ")));
    }
    QSqlQuery q2(db_);
    q2.prepare(QStringLiteral("SELECT t.* FROM tracks t WHERE %1 ORDER BY t.title LIMIT ?")
                   .arg(where_clauses.join(" AND ")));
    for (const QString& pattern : like_binds) {
        q2.addBindValue(pattern);
    }
    q2.addBindValue(limit);
    if (q2.exec()) {
        while (q2.next()) {
            result.append(row_to_track(q2));
        }
    }
    return result;
}

LibraryTrack LibraryRepo::row_to_track(const QSqlQuery& q)
{
    LibraryTrack t;
    t.track_id               = TrackId(q.value("track_id").toString());
    t.filepath               = q.value("path").toString();
    t.file_size              = q.value("file_size").toLongLong();
    t.mtime                  = q.value("mtime").toLongLong();
    t.duration_ms            = q.value("duration_ms").toInt();
    t.missing                = q.value("missing").toInt() != 0;
    t.meta.artist            = q.value("artist").toString();
    t.meta.title             = q.value("title").toString();
    t.meta.album             = q.value("album").toString();
    t.meta.album_artist      = q.value("album_artist").toString();
    t.meta.genre             = q.value("genre").toString();
    t.meta.composer          = q.value("composer").toString();
    t.meta.year              = q.value("year").toInt();
    t.meta.track_number      = q.value("track_number").toInt();
    t.meta.disc_number       = q.value("disc_number").toInt();
    t.meta.disc_total        = q.value("disc_total").toInt();
    t.meta.bitrate           = q.value("bitrate").toInt();
    t.meta.comment           = q.value("comment").toString();
    t.meta.lyrics            = q.value("lyrics").toString();
    t.meta.encoder           = q.value("encoder").toString();
    t.meta.date              = q.value("date").toString();
    t.meta.filepath          = t.filepath;
    t.meta.filename          = QFileInfo(t.filepath).fileName();
    t.meta.duration_s        = t.duration_ms / 1000;
    t.meta.start_at          = 0;
    t.meta.is_valid          = true;
    t.meta.validity          = static_cast<MetaValidity>(q.value("validity").toInt());
    t.meta.unreadable_reason = q.value("unreadable_reason").toString();
    return t;
}
