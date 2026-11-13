#include "model/library/library_scanner.h"
#include "model/library/library_track.h"
#include "support/helpers.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>
#include <cstring>

using namespace test_support;

TEST_CASE("LibraryScanner: 增量扫描分类", "[library]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }
    const QString f1  = make_audio_file(dir.path(), "song1.mp3");
    const QString f2  = make_audio_file(dir.path(), "song2.flac");
    const QString sub = dir.path() + "/sub";
    QDir().mkpath(sub);
    const QString f3 = make_audio_file(sub, "nested.ogg");

    LibraryScanner scanner;
    QVector<TrackUpdate> updates;
    bool finished = false;
    QObject::connect(&scanner, &LibraryScanner::sgn_batch_ready, &scanner,
                     [&](const QVector<TrackUpdate>& batch) {
                         for (const auto& u : batch) {
                             updates.append(u);
                         }
                     });
    QObject::connect(&scanner, &LibraryScanner::sgn_finished, &scanner, [&]() { finished = true; });

    // 首次扫描:全部 added(含嵌套目录)
    scanner.start_scan({dir.path()}, LibrarySnapshot{});
    CHECK(finished);
    CHECK(updates.size() == 3);
    for (const auto& u : updates) {
        CHECK(u.change == TrackChange::Added);
    }
    CHECK(!updates[0].track.track_id.is_null());
    CHECK(!updates[0].track.meta.title.isEmpty()); // 假文件标签无效 → 回退文件名

    // 二次扫描(快照一致):全部 unchanged,无更新
    LibrarySnapshot snap;
    for (const auto& u : updates) {
        snap.insert(u.path, FileStamp{u.track.file_size, u.track.mtime, u.track.track_id});
    }
    updates.clear();
    finished = false;
    scanner.start_scan({dir.path()}, snap);
    CHECK(finished);
    CHECK(updates.isEmpty());

    // 删除一个文件:检测 missing
    QFile::remove(f1);
    updates.clear();
    finished = false;
    scanner.start_scan({dir.path()}, snap);
    CHECK(finished);
    CHECK(updates.size() == 1);
    CHECK(updates[0].change == TrackChange::Missing);
    CHECK(updates[0].path == norm(f1));
}

TEST_CASE("LibraryScanner: 重命名/移动识别", "[library]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }
    const QString f1  = make_audio_file(dir.path(), "song1.mp3");
    const QString f2  = make_audio_file(dir.path(), "song2.flac");
    const QString sub = dir.path() + "/sub";
    QDir().mkpath(sub);

    LibraryScanner scanner;
    QVector<TrackUpdate> updates;
    QObject::connect(&scanner, &LibraryScanner::sgn_batch_ready, &scanner,
                     [&](const QVector<TrackUpdate>& batch) {
                         for (const auto& u : batch) {
                             updates.append(u);
                         }
                     });
    scanner.start_scan({dir.path()}, LibrarySnapshot{});
    LibrarySnapshot snap;
    for (const auto& u : updates) {
        snap.insert(u.path, FileStamp{u.track.file_size, u.track.mtime, u.track.track_id});
    }
    CHECK(snap.size() == 2);
    const TrackId id1     = snap.value(norm(f1)).track_id;

    // 同目录改名 + 移动到子目录:均识别为 Moved(沿用身份),且不再上报 Missing
    const QString renamed = dir.path() + "/renamed.mp3";
    const QString moved   = sub + "/song2.flac";
    CHECK(QFile::rename(f1, renamed));
    CHECK(QFile::rename(f2, moved));

    updates.clear();
    scanner.start_scan({dir.path()}, snap);
    CHECK(updates.size() == 2);
    bool found_renamed = false;
    for (const auto& u : updates) {
        CHECK(u.change == TrackChange::Moved);
        CHECK(u.old_path != u.path);
        if (u.path == norm(renamed)) {
            found_renamed = true;
            CHECK(u.old_path == norm(f1));
            CHECK(u.track.track_id == id1);
        }
    }
    CHECK(found_renamed);
}

TEST_CASE("LibraryScanner: 恢复文件清除缺失标记", "[library]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }
    make_audio_file(dir.path(), "keep.flac");
    const QString f = make_audio_file(dir.path(), "back.flac");

    LibraryScanner scanner;
    QVector<TrackUpdate> updates;
    QObject::connect(&scanner, &LibraryScanner::sgn_batch_ready, &scanner,
                     [&](const QVector<TrackUpdate>& batch) {
                         for (const auto& u : batch) {
                             updates.append(u);
                         }
                     });
    scanner.start_scan({dir.path()}, LibrarySnapshot{});
    CHECK(updates.size() == 2);
    LibrarySnapshot snap;
    FileStamp stamp;
    for (const auto& u : updates) {
        const FileStamp st{u.track.file_size, u.track.mtime, u.track.track_id};
        snap.insert(u.path, st);
        if (u.path == norm(f)) {
            stamp = st;
        }
    }
    CHECK(!stamp.track_id.is_null());

    // 未标记缺失且未变化 → 不上报
    updates.clear();
    scanner.start_scan({dir.path()}, snap);
    CHECK(updates.isEmpty());

    // 标记为缺失但文件其实在(恢复场景) → 必须上报以清除标记, 身份保持不变
    LibrarySnapshot snap2 = snap;
    FileStamp restored    = snap2.value(norm(f));
    restored.missing      = true;
    snap2.insert(norm(f), restored);
    updates.clear();
    scanner.start_scan({dir.path()}, snap2);
    CHECK(updates.size() == 1);
    if (updates.size() == 1) {
        CHECK(updates[0].change == TrackChange::Modified);
        CHECK(updates[0].path == norm(f));
        CHECK(updates[0].track.track_id == stamp.track_id);
        CHECK(!updates[0].track.missing);
    }
}

TEST_CASE("LibraryScanner: 全量对账与根目录缺失", "[library]")
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    if (!dir.isValid()) {
        return;
    }
    const QString keep = make_audio_file(dir.path(), "keep.flac");
    const QString gone = make_audio_file(dir.path(), "gone.mp3");

    LibraryScanner scanner;
    QVector<TrackUpdate> updates;
    QVector<QPair<QString, bool>> root_status;
    QObject::connect(&scanner, &LibraryScanner::sgn_batch_ready, &scanner,
                     [&](const QVector<TrackUpdate>& batch) {
                         for (const auto& u : batch) {
                             updates.append(u);
                         }
                     });
    QObject::connect(&scanner, &LibraryScanner::sgn_root_status, &scanner,
                     [&](const QString& root, bool missing) {
                         root_status.append(qMakePair(norm(root), missing));
                     });
    scanner.start_scan({dir.path()}, LibrarySnapshot{});
    LibrarySnapshot snap;
    for (const auto& u : updates) {
        snap.insert(u.path, FileStamp{u.track.file_size, u.track.mtime, u.track.track_id});
    }
    CHECK(snap.size() == 2);

    // 删除一个文件;根目录仍可用(还有 keep.flac)
    CHECK(QFile::remove(gone));

    // 增量模式: 只标记 missing
    updates.clear();
    root_status.clear();
    scanner.start_scan({dir.path()}, snap);
    CHECK(updates.size() == 1);
    CHECK(updates[0].change == TrackChange::Missing);
    CHECK(updates[0].path == norm(gone));
    CHECK(root_status.size() == 1);
    CHECK(root_status[0].second == false);

    // 对账模式: 条目失效 → removed
    updates.clear();
    root_status.clear();
    scanner.start_scan({dir.path()}, snap, ScanMode::Reconcile);
    CHECK(updates.size() == 1);
    CHECK(updates[0].change == TrackChange::Removed);
    CHECK(updates[0].path == norm(gone));
    CHECK(root_status.size() == 1);
    CHECK(root_status[0].second == false);
    CHECK(QFileInfo::exists(keep)); // 存活文件不受对账影响

    // 根目录整体消失(未挂载/被改名): 只标注根缺失, 不产生曲目更新
    QTemporaryDir mount_root;
    CHECK(mount_root.isValid());
    const QString sub = mount_root.path() + "/lib";
    QDir().mkpath(sub);
    const QString f = make_audio_file(sub, "song.flac");
    updates.clear();
    scanner.start_scan({sub}, LibrarySnapshot{});
    CHECK(updates.size() == 1);
    LibrarySnapshot sub_snap;
    for (const auto& u : updates) {
        sub_snap.insert(u.path, FileStamp{u.track.file_size, u.track.mtime, u.track.track_id});
    }
    CHECK(QDir(sub).removeRecursively());
    CHECK(!QFileInfo::exists(f));
    updates.clear();
    root_status.clear();
    scanner.start_scan({sub}, sub_snap, ScanMode::Reconcile);
    CHECK(updates.isEmpty()); // 不混用曲目缺失/删除
    CHECK(root_status.size() == 1);
    CHECK(root_status[0].first == norm(sub));
    CHECK(root_status[0].second == true);

    // 目录仍存在但被清空(挂载点仍在、内容不可见): 同样只标注根缺失
    QTemporaryDir empty_root;
    const QString sub2 = empty_root.path() + "/lib";
    QDir().mkpath(sub2);
    const QString f2 = make_audio_file(sub2, "song2.flac");
    updates.clear();
    scanner.start_scan({sub2}, LibrarySnapshot{});
    CHECK(updates.size() == 1);
    LibrarySnapshot sub2_snap;
    for (const auto& u : updates) {
        sub2_snap.insert(u.path, FileStamp{u.track.file_size, u.track.mtime, u.track.track_id});
    }
    CHECK(QFile::remove(f2));
    updates.clear();
    root_status.clear();
    scanner.start_scan({sub2}, sub2_snap, ScanMode::Reconcile);
    CHECK(updates.isEmpty());
    CHECK(root_status.size() == 1);
    CHECK(root_status[0].second == true);
}

TEST_CASE("LibraryScanner: 内容校验(非音频/0 字节/不可定论)", "[library][scanner]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    // 真实音频(最小 WAV)
    const QString wav = dir.path() + "/tone.wav";
    {
        QByteArray data(44 + 160, '\0');
        std::memcpy(data.data(), "RIFF", 4);
        const quint32 riff = 36 + 160;
        std::memcpy(data.data() + 4, &riff, 4);
        std::memcpy(data.data() + 8, "WAVEfmt ", 8);
        const quint32 fmt = 16;
        std::memcpy(data.data() + 16, &fmt, 4);
        const quint16 pcm = 1, ch = 1, bits = 16;
        const quint32 sr = 8000, br = 16000;
        const quint16 align = 2;
        std::memcpy(data.data() + 20, &pcm, 2);
        std::memcpy(data.data() + 22, &ch, 2);
        std::memcpy(data.data() + 24, &sr, 4);
        std::memcpy(data.data() + 28, &br, 4);
        std::memcpy(data.data() + 32, &align, 2);
        std::memcpy(data.data() + 34, &bits, 2);
        std::memcpy(data.data() + 36, "data", 4);
        const quint32 data_size = 160;
        std::memcpy(data.data() + 40, &data_size, 4);
        QFile f(wav);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(data);
    }

    // 改名的图片(明确非音频)
    const QString fake = dir.path() + "/cover.mp3";
    {
        QFile f(fake);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::fromHex("89504e470d0a1a0a")); // PNG magic
        f.write(QByteArray(100, '\0'));
    }

    // 0 字节文件(明确非音频)
    const QString empty = dir.path() + "/empty.flac";
    {
        QFile f(empty);
        REQUIRE(f.open(QIODevice::WriteOnly));
    }

    // 扩展名与内容不符但可播放: 保留(标注 taglib 无法解析)
    const QString mismatch = dir.path() + "/actually_wav.flac";
    {
        QFile src(wav);
        REQUIRE(src.open(QIODevice::ReadOnly));
        QFile dst(mismatch);
        REQUIRE(dst.open(QIODevice::WriteOnly));
        dst.write(src.readAll());
    }

    // 既不可解析也不可探测: 保留为 Unreadable
    const QString unknown = dir.path() + "/unknown.mp3";
    {
        QFile f(unknown);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("dummy audio data");
    }

    LibraryScanner scanner;
    QVector<TrackUpdate> updates;
    int skipped    = -1;
    int unreadable = -1;
    bool finished  = false;
    QObject::connect(&scanner, &LibraryScanner::sgn_batch_ready, &scanner,
                     [&](const QVector<TrackUpdate>& batch) {
                         for (const auto& u : batch) {
                             updates.append(u);
                         }
                     });
    QObject::connect(&scanner, &LibraryScanner::sgn_finished, &scanner,
                     [&](int skipped_not_audio, int unreadable_count) {
                         skipped    = skipped_not_audio;
                         unreadable = unreadable_count;
                         finished   = true;
                     });

    scanner.start_scan({dir.path()}, LibrarySnapshot{});
    CHECK(finished);
    CHECK(skipped == 2);    // cover.mp3 + empty.flac
    CHECK(unreadable == 1); // unknown.mp3 保留并标记

    QSet<QString> paths;
    for (const auto& u : updates) {
        paths.insert(QFileInfo(u.path).fileName());
    }
    CHECK(paths.contains("tone.wav"));
    CHECK(paths.contains("actually_wav.flac")); // 扩展名不符但可播放 → 保留
    CHECK(paths.contains("unknown.mp3"));       // 无法定论 → 保留
    CHECK(!paths.contains("cover.mp3"));        // 明确非音频 → 不入库
    CHECK(!paths.contains("empty.flac"));

    // 真实音频的容器识别结果为 Ok, 无法定论的标记为 Unreadable
    for (const auto& u : updates) {
        if (QFileInfo(u.path).fileName() == "tone.wav") {
            CHECK(u.track.meta.validity == MetaValidity::Ok);
        } else if (QFileInfo(u.path).fileName() == "actually_wav.flac") {
            CHECK(u.track.meta.validity == MetaValidity::Ok);
        } else if (QFileInfo(u.path).fileName() == "unknown.mp3") {
            CHECK(u.track.meta.validity == MetaValidity::Unreadable);
            CHECK(!u.track.meta.unreadable_reason.isEmpty());
        }
    }
}
