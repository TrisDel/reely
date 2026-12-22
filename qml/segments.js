.pragma library

// How the screensaver plays a clip: a long video becomes a series of
// "virtual segments" of about three minutes, starting at random points, so
// one hour-long compilation feels as varied as many short clips. Fades
// between segments hide the jumps.
//
// If the file has chapters (many compilations have one per scene), segments
// start exactly at a scene and end where a scene ends.
//
//   runtime   clip length in seconds
//   chapters  chapter start times in seconds (may be empty)
//   rand      a function returning [0, 1) (Math.random; fixed in tests)
// Returns { start, end } in seconds; end === 0 means "play to the end".

var SEGMENT = 180        // target length of one segment
var SHORT = 270          // clips up to this long simply play whole
var MIN_SCENE = 45       // a chapter-aligned segment lasts at least this
var TAIL = 30            // never start this close to the end

function plan(runtime, chapters, rand) {
    if (!(runtime > SHORT))
        return { start: 0, end: 0 }

    var starts = (chapters || []).filter(function (c) { return c >= 0 && c < runtime - TAIL })
    starts.sort(function (a, b) { return a - b })

    if (starts.length >= 2) {
        // Start at a random chapter, end at the first chapter boundary that
        // gives at least MIN_SCENE seconds, extended scene by scene up to
        // about one segment; never past the end of the file.
        var i = Math.floor(rand() * starts.length)
        var start = starts[i]
        var end = runtime
        for (var j = i + 1; j < starts.length; ++j) {
            if (starts[j] - start >= MIN_SCENE) {
                end = starts[j]
                // Take the next scene too while it still fits in a segment.
                while (j + 1 < starts.length && starts[j + 1] - start <= SEGMENT) {
                    ++j
                    end = starts[j]
                }
                break
            }
        }
        // A single huge chapter: cut it to a segment like any other video.
        if (end - start > SEGMENT * 1.7)
            end = start + SEGMENT
        return { start: start, end: end >= runtime ? 0 : end }
    }

    // No chapters: a random window of SEGMENT seconds.
    var s = Math.floor(rand() * (runtime - SEGMENT - TAIL))
    return { start: s, end: s + SEGMENT }
}

// Play order for n clips: a fresh shuffle each round (the server's "random"
// order isn't always random), never starting with `last`, the clip that
// just played, so nothing plays twice in a row across rounds.
function shuffle(n, last, rand) {
    var order = []
    for (var i = 0; i < n; ++i) order.push(i)
    for (var k = n - 1; k > 0; --k) {
        var j = Math.floor(rand() * (k + 1))
        var t = order[k]; order[k] = order[j]; order[j] = t
    }
    if (n > 1 && order[0] === last) {
        var s = order[0]; order[0] = order[1]; order[1] = s
    }
    return order
}
