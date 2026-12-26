#pragma once

#include "Backend.h"

#include <functional>

// Finding one episode, for voice control: "the next episode of Breaking Bad",
// "Breaking Bad season two episode five", "next episode" while one plays.
namespace Episodes {

// which: 0 the one to go on with; -1 the newest; otherwise season * 1000 +
// episode, where season 0 is the one you're in, and episode 0 the first one
// of that season you haven't seen. An empty item: there's none.
void pick(Backend *backend, const QString &seriesId, int which, std::function<void(MediaItem)> done);
// The one after this one, also over the end of a season.
void after(Backend *backend, const QString &seriesId, int season, int episode, std::function<void(MediaItem)> done);

} // namespace Episodes
