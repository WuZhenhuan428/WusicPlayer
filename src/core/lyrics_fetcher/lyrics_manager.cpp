#include "core/lyrics_fetcher/lyrics_manager.h"

namespace lyrics_fetcher
{

namespace
{
class CollectSink final : public LyricsSink
{
public:
    LyricMeta create_lyric() override
    {
        return LyricMeta{};
    }

    void add_lyric(const LyricMeta& meta) override
    {
        items_.push_back(meta);
    }

    QVector<LyricMeta> take()
    {
        return std::move(items_);
    }

private:
    QVector<LyricMeta> items_;
};
} // namespace

LyricsManager::LyricsManager()
{
    // 网易云歌词源当前实现已失效并被暂时剔除，待重写后再注册平台
}

QVector<LyricMeta> LyricsManager::fetch(const TrackMeta& meta, QNetworkAccessManager* nam,
                                        const QVector<Platform>& platforms) const
{
    QVector<LyricMeta> all;
    if (!nam) {
        return all;
    }

    CollectSink sink;
    for (const auto& entry : entries_) {
        if (!platforms.isEmpty() && !platforms.contains(entry.platform)) {
            continue;
        }
        entry.fetch_fn(meta, sink, nam);
    }

    all = sink.take();
    return all;
}

} // namespace lyrics_fetcher
