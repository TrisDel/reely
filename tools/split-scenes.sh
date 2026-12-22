#!/bin/sh
# Prepare a long video for reely's screensaver: find where the scenes change
# and either mark them as chapters (one file) or split the video into clips.
#
# reely plays long screensaver videos a few minutes at a time anyway; with
# chapters, each of those segments starts and ends exactly at a scene change
# instead of at a random second. Splitting gives separate clips instead,
# for players or libraries that prefer short files.
#
#   tools/split-scenes.sh [options] INPUT [OUTPUT]
#
#   --chapters        write a copy of INPUT with a chapter at each cut
#                     (lossless; OUTPUT is a file, default "INPUT (scenes).mkv")
#   (default)         split into clips (OUTPUT is a directory, default
#                     INPUT-clips/), named NAME-001.EXT, NAME-002.EXT, ...
#   --min SECONDS     shortest scene/clip (default 20): quick cuts are joined
#   --max SECONDS     longest clip (default 180): longer scenes are cut there
#   --threshold N     scene-change sensitivity, 0..1 (default 0.3; lower
#                     finds more cuts)
#   --exact           re-encode (HEVC) so clips start exactly at the cut;
#                     without it, the lossless split moves each cut to the
#                     next keyframe, usually less than a few seconds later
#   --no-audio        leave out the audio (the screensaver is silent anyway)
#   --dry-run         only print the cut points
#
# Needs ffmpeg and ffprobe. Scene detection decodes the whole video once
# (scaled down, so it is reasonably quick; a 4K hour takes some minutes).
set -eu

MIN=20
MAX=180
THRESHOLD=0.3
MODE="split"
EXACT=0
AUDIO="-map 0:a?"
DRY=0

usage() { sed -n '2,27p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }
die() { echo "split-scenes: $*" >&2; exit 1; }

# Jellyfin treats a file whose name ends like this as an "extra" belonging
# to some film (a trailer, a clip, ...) and hides it in a library of its own.
warn_extra_name() {
    stem=$(basename "${1%.*}" | sed 's/[0-9]*$//' | tr '[:upper:]' '[:lower:]')
    for suffix in -trailer .trailer _trailer " trailer" -sample .sample _sample " sample" \
                  -scene -clip -interview -behindthescenes -deleted -deletedscene \
                  -featurette -short -other -extra; do
        case "$stem" in
            *"$suffix") echo "split-scenes: warning: Jellyfin hides files whose name ends in" \
                             "\"$suffix\" (it takes them for extras); rename $(basename "$1")" >&2
                        return ;;
        esac
    done
}

while [ $# -gt 0 ]; do
    case "$1" in
        --chapters) MODE=chapters ;;
        --min) MIN=$2; shift ;;
        --max) MAX=$2; shift ;;
        --threshold) THRESHOLD=$2; shift ;;
        --exact) EXACT=1 ;;
        --no-audio) AUDIO="" ;;
        --dry-run) DRY=1 ;;
        -h|--help) usage ;;
        --) shift; break ;;
        -*) echo "unknown option: $1" >&2; usage 1 ;;
        *) break ;;
    esac
    shift
done
[ $# -ge 1 ] || usage 1
IN=$1
OUT=${2:-}
[ -f "$IN" ] || die "no such file: $IN"
for tool in ffmpeg ffprobe; do
    command -v "$tool" >/dev/null || die "needs $tool (apt install ffmpeg)"
done
awk -v a="$MIN" -v b="$MAX" 'BEGIN { exit !(a > 0 && b > a) }' || die "need 0 < --min < --max"

base=$(basename "$IN")
name=${base%.*}
ext=${base##*.}
[ "$ext" = "$base" ] && ext=mkv

duration=$(ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 "$IN")
[ -n "$duration" ] || die "can't read the duration of $IN"

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# 1. Scene changes: timestamps where the picture differs enough from the one
#    before. Scaled down first; that's plenty to see a cut and much faster.
echo "Finding scene changes in $base ($(printf '%.0f' "$duration") s)..." >&2
ffmpeg -hide_banner -nostats -i "$IN" -map 0:v:0 -an -sn \
    -vf "scale=320:-2,select='gt(scene,$THRESHOLD)',showinfo" -f null - 2>&1 \
    | sed -n 's/.*pts_time:\([0-9.]*\).*/\1/p' > "$tmp/scenes"
echo "$(wc -l < "$tmp/scenes") scene changes found" >&2

# 2. Cut points: from each cut, take the last scene change that keeps the
#    clip between MIN and MAX long; no scene change there means a hard cut at
#    MAX. A short leftover at the end is joined to the last clip.
awk -v min="$MIN" -v max="$MAX" -v dur="$duration" '
    { s[n++] = $1 + 0 }
    END {
        start = 0; i = 0
        while (dur - start > max) {
            best = -1
            for (; i < n && s[i] <= start + max; i++)
                if (s[i] >= start + min) best = s[i]
            cut = best >= 0 ? best : start + max
            if (dur - cut < min) break
            printf "%.3f\n", cut
            start = cut
        }
    }' "$tmp/scenes" > "$tmp/cuts"

cuts=$(paste -sd, "$tmp/cuts")
count=$(( $(wc -l < "$tmp/cuts") + 1 ))
echo "$count parts; cuts at: ${cuts:-none}" >&2
[ "$DRY" = 1 ] && { cat "$tmp/cuts"; exit 0; }

# 3a. Chapters: the same file, losslessly, with a chapter at every cut.
if [ "$MODE" = chapters ]; then
    OUT=${OUT:-${IN%.*} (scenes).mkv}
    warn_extra_name "$OUT"
    {
        echo ";FFMETADATA1"
        prev=0; n=1
        for t in $(cat "$tmp/cuts") "$duration"; do
            printf '[CHAPTER]\nTIMEBASE=1/1000\nSTART=%s\nEND=%s\ntitle=Scene %d\n' \
                "$(awk -v t="$prev" 'BEGIN { printf "%d", t * 1000 }')" \
                "$(awk -v t="$t" 'BEGIN { printf "%d", t * 1000 }')" "$n"
            prev=$t; n=$((n + 1))
        done
    } > "$tmp/chapters.txt"
    # shellcheck disable=SC2086 # $AUDIO is a list of options
    ffmpeg -hide_banner -loglevel warning -y -i "$IN" -i "$tmp/chapters.txt" \
        -map 0:v $AUDIO -map_metadata 0 -map_chapters 1 -c copy "$OUT"
    echo "Wrote $OUT with $count chapters." >&2
    exit 0
fi

# 3b. Clips.
OUT=${OUT:-${IN%.*}-clips}
mkdir -p "$OUT"
pattern="$OUT/$name-%03d.$ext" # ffmpeg/printf numbering, from 000
if [ "$EXACT" = 1 ]; then
    # Each clip encoded on its own from exactly its cut to the next.
    prev=0; n=0
    for t in $(cat "$tmp/cuts") "$duration"; do
        len=$(awk -v a="$prev" -v b="$t" 'BEGIN { printf "%.3f", b - a }')
        # shellcheck disable=SC2059 # the pattern is ours
        file=$(printf "$pattern" "$n")
        echo "  $(basename "$file"): ${prev}s +${len}s" >&2
        # shellcheck disable=SC2086 # $AUDIO is a list of options
        ffmpeg -hide_banner -loglevel warning -nostdin -y -ss "$prev" -i "$IN" -t "$len" \
            -map 0:v:0 $AUDIO -c:v libx265 -preset medium -crf 20 -pix_fmt yuv420p10le \
            -tag:v hvc1 -x265-params log-level=error -c:a aac -b:a 192k "$file"
        prev=$t; n=$((n + 1))
    done
else
    # Lossless: each clip starts at the first keyframe at or after its cut.
    # shellcheck disable=SC2086
    ffmpeg -hide_banner -loglevel warning -y -i "$IN" -map 0:v:0 $AUDIO -c copy \
        -f segment ${cuts:+-segment_times "$cuts"} -reset_timestamps 1 "$pattern"
fi
made=0
for f in "$OUT/$name"-[0-9][0-9][0-9]."$ext"; do [ -e "$f" ] && made=$((made + 1)); done
echo "Wrote $made clips to $OUT/" >&2
