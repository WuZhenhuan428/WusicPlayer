#include "model/library/library_browse_model.h"

#include "core/dsl/lexer.h"
#include "core/dsl/parser.h"
#include "core/dsl/registry.h"
#include "core/dsl/track_meta_row.h"
#include "core/search_types.h"
#include "core/utils/meta.hpp"
#include "model/library/library_manager.h"

#include <QCollator>
#include <QColor>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeData>

#include <ranges>

#include "core/logger/logger_manager.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("library_browser", {"console", "gui"});
} // namespace

namespace
{

// 叶节点 internalId 最高位置 1 以区分分组/叶;组编码用 bit16-30,行编码用 bit0-15
constexpr quintptr kLeafBase = static_cast<quintptr>(1) << 31;

quintptr encode_group(int g)
{
    return g + 1;
}

quintptr encode_leaf(int g, int r)
{
    return kLeafBase | (static_cast<quintptr>(g + 1) << 16) | static_cast<quintptr>(r + 1);
}

bool is_leaf(quintptr id)
{
    return id >= kLeafBase;
}

int group_row(quintptr id)
{
    return static_cast<int>(id) - 1;
}

void decode_leaf(quintptr id, int* g, int* r)
{
    *g = static_cast<int>((id >> 16) & 0x7fff) - 1;
    *r = static_cast<int>(id & 0xffff) - 1;
}

QString format_duration(int ms)
{
    const int total_s = ms / 1000;
    const int h       = total_s / 3600;
    const int m       = (total_s % 3600) / 60;
    const int s       = total_s % 60;
    if (h > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(h)
            .arg(m, 2, 10, QLatin1Char('0'))
            .arg(s, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

} // namespace

LibraryBrowseModel::LibraryBrowseModel(LibraryManager* lib, QObject* parent) :
    QAbstractItemModel(parent), lib_(lib)
{
    init_default_columns();
    if (lib_ != nullptr) {
        connect(lib_, &LibraryManager::sgn_library_changed, this, &LibraryBrowseModel::refresh);
    }
    rebuild();
}

void LibraryBrowseModel::init_default_columns()
{
    columns_ = {
        {"Title", SortType::Title},
        {"Artist", SortType::Artist},
        {"Album", SortType::Album},
        {"Duration", SortType::Duration},
    };
}

LibraryGrouping LibraryBrowseModel::grouping() const
{
    return grouping_;
}

const QString& LibraryBrowseModel::dsl_error() const
{
    return dsl_error_;
}

bool LibraryBrowseModel::has_dsl() const
{
    return dsl_ != nullptr;
}

const QString& LibraryBrowseModel::dsl_source() const
{
    return dsl_source_;
}

QString LibraryBrowseModel::keyword() const
{
    return keyword_;
}

LibraryManager* LibraryBrowseModel::library() const
{
    return lib_;
}

void LibraryBrowseModel::insert_column(int index, const TableColumn& column)
{
    if (index < 0 || index > columns_.size()) {
        return;
    }
    beginInsertColumns(QModelIndex(), index, index);
    columns_.insert(index, column);
    endInsertColumns();
}

void LibraryBrowseModel::remove_column(int index)
{
    // 至少保留一列, 避免模型无可显示内容
    if (index < 0 || index >= columns_.size() || columns_.size() <= 1) {
        return;
    }
    beginRemoveColumns(QModelIndex(), index, index);
    columns_.removeAt(index);
    endRemoveColumns();
}

void LibraryBrowseModel::rename_column(int index, const QString& new_name)
{
    if (index < 0 || index >= columns_.size()) {
        return;
    }
    columns_[index].header_name = new_name;
    emit headerDataChanged(Qt::Horizontal, index, index);
}

void LibraryBrowseModel::set_columns(const QVector<TableColumn>& columns)
{
    beginResetModel();
    columns_ = columns;
    if (columns_.isEmpty()) {
        init_default_columns();
    }
    endResetModel();
}

const QVector<TableColumn>& LibraryBrowseModel::get_columns() const
{
    return columns_;
}

void LibraryBrowseModel::set_grouping(LibraryGrouping grouping)
{
    if (grouping_ == grouping) {
        return;
    }
    grouping_ = grouping;
    clear_dsl_grouping(); // 预设切换 → 清除 DSL 自定义分类
    rebuild();
}

bool LibraryBrowseModel::set_dsl_grouping(const QString& expression)
{
    if (expression.trimmed().isEmpty()) {
        clear_dsl_grouping();
        return true;
    }

    dsl::Lexer lexer{QStringView(expression)};
    const auto toks = lexer.tokenize();
    if (lexer.has_error()) {
        dsl_error_ = lexer.error_message();
        return false;
    }
    dsl::Parser parser(toks);
    auto prog = parser.parse();
    if (!prog.ok) {
        dsl_error_ = prog.error;
        return false;
    }
    if (!dsl::Registry::instance().validate(prog)) {
        dsl_error_ = prog.error;
        return false;
    }
    dsl_ = std::make_unique<dsl::Evaluator>(prog);
    dsl_error_.clear();
    dsl_source_ = expression;
    rebuild();
    return true;
}

void LibraryBrowseModel::clear_dsl_grouping()
{
    dsl_.reset();
    dsl_error_.clear();
    dsl_source_.clear();
    rebuild();
}

void LibraryBrowseModel::set_keyword(const QString& keyword)
{
    if (keyword_ == keyword) {
        return;
    }
    keyword_ = keyword;
    rebuild();
}

void LibraryBrowseModel::refresh()
{
    rebuild();
}

void LibraryBrowseModel::on_meta_updated(const QStringList& paths,
                                         const QSet<QString>& changed_properties)
{
    Q_UNUSED(paths)
    if (changed_properties.isEmpty()) {
        return;
    }

    QSet<QString> deps;
    if (dsl_) {
        deps = dsl_->dependent_properties();
    } else {
        switch (grouping_) {
        case LibraryGrouping::Artist:
            deps.insert(QStringLiteral("artist"));
            break;
        case LibraryGrouping::Album:
            deps.insert(QStringLiteral("album"));
            break;
        case LibraryGrouping::Genre:
            deps.insert(QStringLiteral("genre"));
            break;
        case LibraryGrouping::Folder:
            deps.insert(QStringLiteral("directory"));
            deps.insert(QStringLiteral("filepath"));
            break;
        case LibraryGrouping::Year:
            deps.insert(QStringLiteral("year"));
            break;
        case LibraryGrouping::None:
            break;
        }
    }
    for (const QString& prop : changed_properties) {
        if (deps.contains(prop)) {
            rebuild();
            return;
        }
    }
    // 非分组字段: 只有当它出现在显示列里才需要刷新(列内容变化)
    QSet<QString> displayed;
    for (const TableColumn& column : columns_) {
        const QString prop = utils::meta::property_for_sort_type(column.sort_type);
        if (!prop.isEmpty()) {
            displayed.insert(prop);
        }
    }
    for (const QString& prop : changed_properties) {
        if (displayed.contains(prop)) {
            rebuild();
            return;
        }
    }
}

void LibraryBrowseModel::set_library(LibraryManager* lib)
{
    if (lib_ == lib) {
        return;
    }
    if (lib_ != nullptr) {
        disconnect(lib_, nullptr, this, nullptr);
    }
    lib_ = lib;
    if (lib_ != nullptr) {
        connect(lib_, &LibraryManager::sgn_library_changed, this, &LibraryBrowseModel::refresh);
    }
    rebuild();
}

std::optional<TrackId> LibraryBrowseModel::track_id_at(const QModelIndex& index) const
{
    if (!index.isValid()) {
        return std::nullopt;
    }
    const auto id = index.internalId();
    if (!is_leaf(id)) {
        return std::nullopt;
    }
    int g = 0;
    int r = 0;
    decode_leaf(id, &g, &r);
    if (g < 0 || g >= groups_.size()) {
        return std::nullopt;
    }
    const auto& tracks = groups_.at(g).tracks;
    if (r < 0 || r >= tracks.size()) {
        return std::nullopt;
    }
    return tracks.at(r)->track_id;
}

QVector<TrackId> LibraryBrowseModel::collect_track_ids(const QModelIndexList& indexes) const
{
    QVector<TrackId> result;
    for (const QModelIndex& index : indexes) {
        if (!index.isValid()) {
            continue;
        }
        if (const auto tid = track_id_at(index)) {
            if (!result.contains(*tid)) {
                result.push_back(*tid);
            }
            continue;
        }
        // 分组节点:展开为该组全部曲目
        const quintptr id = index.internalId();
        if (!is_leaf(id)) {
            const int g = group_row(id);
            if (g >= 0 && g < groups_.size()) {
                for (const auto& t : groups_.at(g).tracks) {
                    if (!result.contains(t->track_id)) {
                        result.push_back(t->track_id);
                    }
                }
            }
        }
    }
    return result;
}

Qt::ItemFlags LibraryBrowseModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags f = QAbstractItemModel::flags(index);
    if (index.isValid()) {
        f |= Qt::ItemIsDragEnabled;
    }
    return f;
}

QStringList LibraryBrowseModel::mimeTypes() const
{
    return {QString::fromLatin1(wusic::kLibraryTracksMime)};
}

QMimeData* LibraryBrowseModel::mimeData(const QModelIndexList& indexes) const
{
    // 多选混合语义:全组节点 或 全曲目行 有效;混合 → 拒绝并记录日志
    bool has_group = false;
    bool has_leaf  = false;
    for (const QModelIndex& index : indexes) {
        if (!index.isValid()) {
            continue;
        }
        if (index.parent().isValid()) {
            has_leaf = true;
        } else {
            has_group = true;
        }
    }
    if (has_group && has_leaf) {
        logger->warn("[LibraryBrowseModel] mixed drag selection (group + track) rejected");
        return nullptr;
    }
    const QVector<TrackId> tids = collect_track_ids(indexes);
    if (tids.isEmpty()) {
        return nullptr;
    }
    QJsonArray arr;
    for (const TrackId& tid : tids) {
        arr.append(tid.to_string_without_brace());
    }
    auto* mime = new QMimeData;
    mime->setData(QString::fromLatin1(wusic::kLibraryTracksMime),
                  QJsonDocument(arr).toJson(QJsonDocument::Compact));
    return mime;
}

QModelIndex LibraryBrowseModel::index(int row, int column, const QModelIndex& parent) const
{
    if (row < 0 || column < 0 || column >= columnCount(parent)) {
        return {};
    }
    if (!parent.isValid()) {
        if (row >= groups_.size()) {
            return {};
        }
        return createIndex(row, column, encode_group(row));
    }
    const int g = group_row(parent.internalId());
    if (g < 0 || g >= groups_.size() || row >= groups_.at(g).tracks.size()) {
        return {};
    }
    return createIndex(row, column, encode_leaf(g, row));
}

QModelIndex LibraryBrowseModel::parent(const QModelIndex& child) const
{
    if (!child.isValid()) {
        return {};
    }
    const quintptr id = child.internalId();
    if (!is_leaf(id)) {
        return {}; // 分组节点 → 根
    }
    int g                  = 0;
    [[maybe_unused]] int r = 0;
    decode_leaf(id, &g, &r);
    if (g < 0 || g >= groups_.size()) {
        return {};
    }
    return createIndex(g, 0, encode_group(g));
}

int LibraryBrowseModel::rowCount(const QModelIndex& parent) const
{
    if (!parent.isValid()) {
        return static_cast<int>(groups_.size());
    }
    const quintptr id = parent.internalId();
    if (is_leaf(id)) {
        return 0; // 叶节点没有子
    }
    const int g = group_row(id);
    if (g < 0 || g >= groups_.size()) {
        return 0;
    }
    return static_cast<int>(groups_.at(g).tracks.size());
}

int LibraryBrowseModel::columnCount([[maybe_unused]] const QModelIndex& parent) const
{
    return static_cast<int>(columns_.size());
}

QVariant LibraryBrowseModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return {};
    }
    const int col     = index.column();
    const quintptr id = index.internalId();

    if (!is_leaf(id)) {
        // 分组节点:第一列显示组名 + 计数
        if (role == Qt::DisplayRole && col == 0) {
            const int g = group_row(id);
            if (g < 0 || g >= groups_.size()) {
                return {};
            }
            const Group& group = groups_.at(g);
            QString key        = group.key;
            if (grouping_ == LibraryGrouping::None) {
                key = QStringLiteral("All Tracks");
            } else if (key.isEmpty()) {
                key = QStringLiteral("(Unknown)");
            }
            return QStringLiteral("%1 (%2)").arg(key).arg(group.tracks.size());
        }
        return {};
    }

    int g = 0;
    int r = 0;
    decode_leaf(id, &g, &r);
    if (g < 0 || g >= groups_.size()) {
        return {};
    }
    const auto& tracks = groups_.at(g).tracks;
    if (r < 0 || r >= tracks.size()) {
        return {};
    }
    const auto& lt = tracks.at(r);

    if (role == Qt::DisplayRole) {
        if (col < 0 || col >= columns_.size()) {
            return {};
        }
        const TableColumn& column = columns_.at(col);
        if (column.sort_type == SortType::NotSorted) {
            return {};
        }
        if (column.sort_type == SortType::Duration) {
            const int ms = lt->duration_ms > 0 ? lt->duration_ms : lt->meta.duration_s * 1000;
            return format_duration(ms);
        }
        if (column.sort_type == SortType::Title) {
            // 无标签时回退文件名(分组键也以此为准)
            return lt->meta.title.isEmpty() ? lt->meta.filename : lt->meta.title;
        }
        return utils::meta::get_value(lt->meta, column.sort_type);
    }
    if (role == Qt::ToolTipRole) {
        if (!lt->meta.unreadable_reason.isEmpty()) {
            return lt->filepath + QLatin1Char('\n') + lt->meta.unreadable_reason;
        }
        return lt->filepath;
    }
    if (role == Qt::ForegroundRole && (lt->missing || lt->meta.validity != MetaValidity::Ok)) {
        return QColor(128, 128, 128); // 缺失 / 暂时读不到: 灰显但保留
    }
    return {};
}

QVariant LibraryBrowseModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    if (section < 0 || section >= columns_.size()) {
        return {};
    }
    return columns_.at(section).header_name;
}

QString LibraryBrowseModel::group_key(const LibraryTrack& lt) const
{
    // DSL 自定义分类优先(单级视图: bucket 全量; group 取第一级键)
    if (dsl_) {
        dsl::TrackMetaRow row(&lt.meta, lt.filepath, lt.missing ? 1 : 0);
        if (dsl_->has_bucket()) {
            return dsl_->bucket_key(row);
        }
        if (dsl_->has_group()) {
            const auto keys = dsl_->group_keys(row);
            return keys.isEmpty() ? QString() : keys[0];
        }
        return {};
    }

    switch (grouping_) {
    case LibraryGrouping::None:
        return {};
    case LibraryGrouping::Artist:
        return lt.meta.artist;
    case LibraryGrouping::Album:
        return lt.meta.album;
    case LibraryGrouping::Genre:
        return lt.meta.genre;
    case LibraryGrouping::Folder:
        return QFileInfo(lt.filepath).absolutePath();
    case LibraryGrouping::Year:
        return lt.meta.year > 0 ? QString::number(lt.meta.year) : QString();
    }
    return {};
}

void LibraryBrowseModel::sort_tracks(QVector<std::shared_ptr<const LibraryTrack>>& tracks)
{
    // DSL sort 优先(组内排序)
    if (dsl_ && dsl_->has_sort()) {
        std::ranges::sort(tracks, [&](const std::shared_ptr<const LibraryTrack>& a,
                                      const std::shared_ptr<const LibraryTrack>& b) {
            dsl::TrackMetaRow ra(&a->meta, a->filepath, a->missing ? 1 : 0);
            dsl::TrackMetaRow rb(&b->meta, b->filepath, b->missing ? 1 : 0);
            return dsl_->less(ra, rb);
        });
        return;
    }
    // 默认: track_number → title
    std::ranges::sort(tracks, [](const std::shared_ptr<const LibraryTrack>& a,
                                 const std::shared_ptr<const LibraryTrack>& b) {
        const int tn_a = a->meta.track_number > 0 ? a->meta.track_number : 1000000;
        const int tn_b = b->meta.track_number > 0 ? b->meta.track_number : 1000000;
        if (tn_a != tn_b) {
            return tn_a < tn_b;
        }
        return a->meta.title.toLower() < b->meta.title.toLower();
    });
}

void LibraryBrowseModel::sort_groups()
{
    // DSL 分类: 组间按键排序(QCollator, 语言感知); group 首级方向生效
    if (dsl_) {
        bool desc = false;
        if (dsl_->has_group() && !dsl_->group_items().isEmpty()) {
            desc = dsl_->group_items()[0].desc;
        }
        QCollator coll;
        coll.setCaseSensitivity(Qt::CaseInsensitive);
        std::ranges::sort(groups_, [&](const Group& a, const Group& b) {
            const int c = coll.compare(a.key, b.key);
            return desc ? (c > 0) : (c < 0);
        });
        return;
    }

    if (grouping_ == LibraryGrouping::Year) {
        std::ranges::sort(groups_, [](const Group& a, const Group& b) {
            return a.key.toInt() > b.key.toInt(); // 年份降序
        });
        return;
    }
    // 空键("(Unknown)")排最后;其余按名称
    std::ranges::sort(groups_, [](const Group& a, const Group& b) {
        const QString ka = a.key.isEmpty() ? QStringLiteral("\uffff") : a.key;
        const QString kb = b.key.isEmpty() ? QStringLiteral("\uffff") : b.key;
        return ka.toLower() < kb.toLower();
    });
}

void LibraryBrowseModel::rebuild()
{
    QVector<std::shared_ptr<const LibraryTrack>> tracks;
    if (lib_ != nullptr) {
        if (keyword_.trimmed().isEmpty()) {
            // 全量:内存索引(共享引用, 零拷贝)
            const auto& idx = lib_->index();
            tracks.reserve(idx.size());
            for (const auto& lt : idx) {
                tracks.append(lt);
            }
        } else {
            // 搜索:FTS5(Plain),限量
            tracks = lib_->search(keyword_.trimmed(), SearchQueryMode::Plain, 500);
        }
    }

    QHash<QString, QVector<std::shared_ptr<const LibraryTrack>>> by_key;
    for (const auto& lt : tracks) {
        by_key[group_key(*lt)].append(lt);
    }

    beginResetModel();
    groups_.clear();
    groups_.reserve(by_key.size());
    for (auto it = by_key.begin(); it != by_key.end(); ++it) {
        Group g;
        g.key    = it.key();
        g.tracks = it.value();
        sort_tracks(g.tracks);
        groups_.append(g);
    }
    sort_groups();
    endResetModel();
}
