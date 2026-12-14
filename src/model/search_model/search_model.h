#pragma once

#include "core/search_types.h"
#include <QAbstractTableModel>
#include <QObject>
#include <QString>
#include <QVector>

class ISearchBackend;

class SearchModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum class Column : int
    {
        Title = 0,
        Artist,
        AlbumArtist,
        Album,
        Duration,
        Score,
        Count,
    };

    explicit SearchModel(ISearchBackend* backend = nullptr, QObject* parent = nullptr);

    void search_request(SearchQuery query);
    void set_results(const QVector<SearchHint>& results);
    void set_backend(ISearchBackend* backend);
    void clear_results();

    [[nodiscard]] TrackId track_id_at(int row) const;
    [[nodiscard]] SearchHint hint_at(int row) const;
    [[nodiscard]] int total_hits() const;
    [[nodiscard]] const SearchQuery& last_query() const;

    [[nodiscard]] QModelIndex index(int row, int column,
                                    const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index,
                                int role = Qt::DisplayRole) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                      int role) const override;

private:
    [[nodiscard]] QModelIndex parent(const QModelIndex& child) const override;
    ISearchBackend* backend_ = nullptr;
    QVector<SearchHint> search_hint_;
    SearchQuery last_query_;
};
