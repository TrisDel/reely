#include "Episodes.h"

#include <QPointer>

namespace {

using Items = QList<MediaItem>;

const MediaItem *seasonNumber(const Items &seasons, int number)
{
    for (const MediaItem &s : seasons)
        if (s.indexNumber == number)
            return &s;
    return nullptr;
}

// Specials (season 0) don't count, unless there's nothing else.
const MediaItem *newestSeason(const Items &seasons)
{
    const MediaItem *best = nullptr;
    for (const MediaItem &s : seasons)
        if (!best || s.indexNumber > best->indexNumber)
            best = &s;
    return best;
}

} // namespace

void Episodes::pick(Backend *backend, const QString &seriesId, int which, std::function<void(MediaItem)> done)
{
    if (which == 0) {
        backend->nextUp(seriesId, std::move(done));
        return;
    }
    const int season = which < 0 ? -1 : which / 1000, episode = which < 0 ? -1 : which % 1000;
    QPointer<Backend> self(backend);
    if (season == 0) {                       // only "episode five": of the season you're in
        backend->nextUp(seriesId, [self, seriesId, episode, done](const MediaItem &now) {
            if (self && !now.id.isEmpty())
                pick(self, seriesId, std::max(1, now.parentIndexNumber) * 1000 + episode, done);
            else
                done({});
        });
        return;
    }
    backend->fetch(backend->seasonsSource(seriesId), [self, seriesId, season, episode, done](const Items &seasons) {
        const MediaItem *s = season < 0 ? newestSeason(seasons) : seasonNumber(seasons, season);
        if (!self || !s) {
            done({});
            return;
        }
        self->fetch(self->episodesSource(seriesId, s->id), [episode, done](const Items &episodes) {
            if (episodes.isEmpty()) {
                done({});
            } else if (episode < 0) {
                done(episodes.last());
            } else if (episode == 0) {
                for (const MediaItem &e : episodes)
                    if (!e.played) {
                        done(e);
                        return;
                    }
                done(episodes.first());
            } else {
                const MediaItem *e = seasonNumber(episodes, episode);
                done(e ? *e : MediaItem{});
            }
        });
    });
}

void Episodes::after(Backend *backend, const QString &seriesId, int season, int episode, std::function<void(MediaItem)> done)
{
    QPointer<Backend> self(backend);
    pick(backend, seriesId, season * 1000 + episode + 1, [self, seriesId, season, done](const MediaItem &next) {
        if (!next.id.isEmpty() || !self)
            done(next);
        else
            pick(self, seriesId, (season + 1) * 1000 + 1, done);
    });
}
