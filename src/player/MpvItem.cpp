#include "MpvItem.h"

#include "core/AudioLevel.h"
#include "core/NowPlaying.h"
#include "core/SleepBlocker.h"

#include <algorithm>
#include <vector>

#include <QGuiApplication>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQuickWindow>
#include <QSettings>

#include "TrackMemory.h"

#include <utility>

#include <mpv/client.h>
#include <mpv/render_gl.h>

namespace {

void *getProcAddress(void *, const char *name)
{
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    return ctx ? reinterpret_cast<void *>(ctx->getProcAddress(QByteArray(name))) : nullptr;
}

void onMpvWakeup(void *ctx)
{
    // Called from an mpv thread: hop to the GUI thread.
    QMetaObject::invokeMethod(static_cast<MpvItem *>(ctx), "processEvents", Qt::QueuedConnection);
}

void onMpvRedraw(void *ctx)
{
    QMetaObject::invokeMethod(static_cast<MpvItem *>(ctx), &QQuickItem::update, Qt::QueuedConnection);
}

enum : uint64_t { ObsTimePos = 1, ObsDuration, ObsPause, ObsBuffering, ObsTrackList };
enum : uint64_t { ReplySubAdd = 100, ReplyAudioAdd };

// Lookups in an mpv_node map (as returned for "track-list").
const mpv_node *nodeValue(const mpv_node &map, const char *key)
{
    if (map.format != MPV_FORMAT_NODE_MAP)
        return nullptr;
    for (int i = 0; i < map.u.list->num; ++i)
        if (qstrcmp(map.u.list->keys[i], key) == 0)
            return &map.u.list->values[i];
    return nullptr;
}
QString nodeString(const mpv_node &map, const char *key)
{
    const mpv_node *v = nodeValue(map, key);
    return v && v->format == MPV_FORMAT_STRING ? QString::fromUtf8(v->u.string) : QString();
}
qint64 nodeInt(const mpv_node &map, const char *key)
{
    const mpv_node *v = nodeValue(map, key);
    return v && v->format == MPV_FORMAT_INT64 ? v->u.int64 : 0;
}
bool nodeFlag(const mpv_node &map, const char *key)
{
    const mpv_node *v = nodeValue(map, key);
    return v && v->format == MPV_FORMAT_FLAG && v->u.flag;
}

class MpvRenderer : public QQuickFramebufferObject::Renderer
{
public:
    MpvRenderer(MpvItem *item, std::shared_ptr<MpvItem::Handles> h)
        : m_item(item), m_h(std::move(h)) {}

    ~MpvRenderer() override
    {
        // Render thread, GL context current: the only correct place to free this.
        if (m_h->gl) {
            mpv_render_context_free(m_h->gl);
            m_h->gl = nullptr;
        }
    }

    void synchronize(QQuickFramebufferObject *item) override { m_window = item->window(); }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override
    {
        if (!m_h->gl) {
            mpv_opengl_init_params glInit{getProcAddress, nullptr};
            mpv_render_param params[4] = {
                {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
                {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glInit},
                {MPV_RENDER_PARAM_INVALID, nullptr},
                {MPV_RENDER_PARAM_INVALID, nullptr},
            };
            // Hand mpv the native display so VA-API frames go to the GPU
            // texture directly (zero-copy) instead of through system memory.
#if QT_CONFIG(wayland)
            if (auto *wl = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
                params[2] = {MPV_RENDER_PARAM_WL_DISPLAY, wl->display()};
#endif
#if QT_CONFIG(xcb)
            if (params[2].type == MPV_RENDER_PARAM_INVALID)
                if (auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>())
                    params[2] = {MPV_RENDER_PARAM_X11_DISPLAY, x11->display()};
#endif
            // Without a native display, mpv can't share VA-API frames with Qt.
            qInfo("reely: mpv render context, native display: %s",
                  params[2].type == MPV_RENDER_PARAM_WL_DISPLAY ? "wayland"
                  : params[2].type == MPV_RENDER_PARAM_X11_DISPLAY ? "x11" : "none");
            if (mpv_render_context_create(&m_h->gl, m_h->mpv, params) < 0)
                qFatal("reely: failed to create mpv OpenGL render context");
            mpv_render_context_set_update_callback(m_h->gl, onMpvRedraw, m_item);
            QMetaObject::invokeMethod(m_item, "onRenderContextReady", Qt::QueuedConnection);
        }
        return QQuickFramebufferObject::Renderer::createFramebufferObject(size);
    }

    void render() override
    {
        if (!m_h->gl)
            return;
        if (m_window)
            m_window->beginExternalCommands();
        QOpenGLFramebufferObject *fbo = framebufferObject();
        mpv_opengl_fbo mpfbo{int(fbo->handle()), fbo->width(), fbo->height(), 0};
        int flipY = 0;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
            {MPV_RENDER_PARAM_FLIP_Y, &flipY},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        mpv_render_context_render(m_h->gl, params);
        // The new video's first picture is in the surface now: it may show.
        if (m_h->awaitingFrame.exchange(false))
            QMetaObject::invokeMethod(m_item, "onFirstFrameDrawn", Qt::QueuedConnection);
        if (m_window)
            m_window->endExternalCommands();
    }

private:
    MpvItem *m_item;
    std::shared_ptr<MpvItem::Handles> m_h;
    QQuickWindow *m_window = nullptr;
};

} // namespace

MpvItem::Handles::~Handles()
{
    if (gl)
        mpv_render_context_free(gl);
    if (mpv)
        mpv_terminate_destroy(mpv);
}

MpvItem::MpvItem(QQuickItem *parent)
    : QQuickFramebufferObject(parent)
    , m_h(std::make_shared<Handles>())
{
    m_h->mpv = mpv_create();
    if (!m_h->mpv)
        qFatal("reely: mpv_create failed");

    auto opt = [this](const char *name, const char *value) {
        mpv_set_option_string(m_h->mpv, name, value);
    };
    opt("vo", "libmpv");
    // VA-API zero-copy first (Intel/AMD), then VA-API with a copy back to
    // RAM (still GPU decode; works even when the GL setup can't share frames),
    // then mpv's other safe options, then software.
    // Override for testing with REEL_HWDEC, e.g. REEL_HWDEC=no for software.
    const QByteArray hwdec = qEnvironmentVariableIsSet("REEL_HWDEC")
        ? qgetenv("REEL_HWDEC") : QByteArrayLiteral("vaapi,vaapi-copy,auto-safe");
    opt("hwdec", hwdec.constData());
    opt("terminal", "yes");
    // REEL_MPV_LOG raises mpv's log level for diagnosis, e.g. REEL_MPV_LOG=v
    // (verbose: shows why each hardware decoder was accepted or rejected).
    const QByteArray mpvLog = qEnvironmentVariableIsSet("REEL_MPV_LOG")
        ? "all=warn,vd=" + qgetenv("REEL_MPV_LOG") + ",vo=" + qgetenv("REEL_MPV_LOG")
              + ",libmpv_render=" + qgetenv("REEL_MPV_LOG")
        : QByteArrayLiteral("all=warn");
    opt("msg-level", mpvLog.constData());
    opt("input-default-bindings", "no");
    opt("ytdl", "no");                  // Jellyfin URLs only: never hand them to youtube-dl
    opt("load-scripts", "no");          // no user mpv scripts inside reely
    opt("input-vo-keyboard", "no");
    opt("osd-level", "0");              // we draw our own OSD in QML
    opt("keep-open", "no");
    opt("cache", "yes");
    opt("demuxer-max-bytes", "256MiB");
    opt("demuxer-readahead-secs", "30");
    opt("sub-auto", "fuzzy");
    opt("audio-display", "no");
    opt("video-sync", "display-resample"); // smooth motion; pairs with refresh-rate matching later

    // Audio passthrough to a receiver/soundbar, from ~/.config/reely/reely.conf:
    //   [audio]
    //   passthrough=ac3,eac3,dts,dts-hd,truehd
    //   maxChannels=8
    // Without it mpv decodes everything to PCM, which works with any TV.
    const QSettings settings;
    // Where the sound goes: ALSA's default, which reely-setup points at the
    // HDMI output with the TV (/etc/asound.conf, through the mixer with a
    // large buffer: straight to the hardware it stuttered). [audio] device=
    // (an mpv audio device) overrides it. Unquoted in reely.conf, a value
    // like alsa/plughw:CARD=x,DEV=5 reads as a list: joined back here.
    const QVariant deviceValue = settings.value("audio/device");
    const QString configuredDevice = (deviceValue.typeId() == QMetaType::QStringList
                                          ? deviceValue.toStringList().join(QLatin1Char(','))
                                          : deviceValue.toString()).trimmed();
    if (!configuredDevice.isEmpty()) {
        opt("audio-device", configuredDevice.toUtf8().constData());
        qInfo("reely: sound to %s (audio/device in reely.conf)", qPrintable(configuredDevice));
    } else {
        qInfo("reely: sound to ALSA's default output (/etc/asound.conf)");
    }
    // Lip sync: [audio] delayMs, negative = sound earlier (for a TV that
    // shows the picture late, or early). Within +/- 2 s.
    const int delayMs = std::clamp(settings.value("audio/delayMs", 0).toInt(), -2000, 2000);
    if (delayMs != 0) {
        opt("audio-delay", QByteArray::number(delayMs / 1000.0, 'f', 3).constData());
        qInfo("reely: sound shifted by %d ms", delayMs);
    }
    const QByteArray spdif = settings.value("audio/passthrough").toString().remove(' ').toLower().toUtf8();
    if (!spdif.isEmpty()) {
        opt("audio-spdif", spdif.constData());
        qInfo("reely: audio passthrough: %s", spdif.constData());
    }
    const int channels = settings.value("audio/maxChannels", 0).toInt();
    if (channels == 2)
        opt("audio-channels", "stereo");
    else if (channels == 6)
        opt("audio-channels", "5.1,stereo");
    else if (channels == 8)
        opt("audio-channels", "7.1,5.1,stereo");
    else
        opt("audio-channels", "auto-safe");

    if (mpv_initialize(m_h->mpv) < 0)
        qFatal("reely: mpv_initialize failed");

    mpv_observe_property(m_h->mpv, ObsTimePos, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_h->mpv, ObsDuration, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_h->mpv, ObsPause, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(m_h->mpv, ObsBuffering, "paused-for-cache", MPV_FORMAT_FLAG);
    mpv_observe_property(m_h->mpv, ObsTrackList, "track-list", MPV_FORMAT_NONE); // re-read on change
    mpv_set_wakeup_callback(m_h->mpv, onMpvWakeup, this);

    // reely's own volume and mute (phone remote, remote volume keys).
    applyAudioLevel();
    connect(AudioLevel::instance(), &AudioLevel::changed, this, &MpvItem::applyAudioLevel);

    // No suspend or screen blanking while a film or highlight plays (not
    // while paused, and never for the silent screensaver).
    connect(this, &MpvItem::activeChanged, this, &MpvItem::updateSleepBlock);
    connect(this, &MpvItem::pausedChanged, this, &MpvItem::updateSleepBlock);
    connect(this, &MpvItem::mutedChanged, this, &MpvItem::updateSleepBlock);
}

void MpvItem::updateSleepBlock()
{
    SleepBlocker::instance()->hold(this, m_active && !m_paused && !m_muted);
}

void MpvItem::applyAudioLevel()
{
    const AudioLevel *level = AudioLevel::instance();
    double volume = level->volume();
    mpv_set_property(m_h->mpv, "volume", MPV_FORMAT_DOUBLE, &volume);
    mpv_set_property_string(m_h->mpv, "mute", level->muted() ? "yes" : "no");
}

MpvItem::~MpvItem()
{
    SleepBlocker::instance()->hold(this, false);
    // Stop callbacks into this object; the renderer may outlive us briefly.
    mpv_set_wakeup_callback(m_h->mpv, nullptr, nullptr);
    if (m_h->gl)
        mpv_render_context_set_update_callback(m_h->gl, nullptr, nullptr);
}

QQuickFramebufferObject::Renderer *MpvItem::createRenderer() const
{
    return new MpvRenderer(const_cast<MpvItem *>(this), m_h);
}

void MpvItem::command(std::initializer_list<const char *> args)
{
    std::vector<const char *> argv(args);
    argv.push_back(nullptr);
    mpv_command_async(m_h->mpv, 0, argv.data());
}

void MpvItem::setMuted(bool muted)
{
    if (m_muted == muted)
        return;
    m_muted = muted;
    // "aid=no" doesn't even decode audio, unlike just setting the volume to 0.
    mpv_set_property_string(m_h->mpv, "aid", muted ? "no" : "auto");
    emit mutedChanged();
}

void MpvItem::setPreferences(const QVariantMap &prefs)
{
    m_prefs = TrackPreferences::fromVariantMap(prefs);
    emit preferencesChanged();
}

void MpvItem::play(const QString &url, const QString &httpHeader, double startSeconds,
                   const QVariantList &externalSubtitles, const QString &audioUrl)
{
    m_externalSubs = externalSubtitles;
    m_tracksApplied = false;
    m_h->awaitingFrame = false;
    setHasFrame(false);   // hide the last video's frame until this one shows
    if (!m_muted)
        NowPlaying::player() = this;   // the phone remote shows what this plays

    if (!httpHeader.isEmpty()) {
        // http-header-fields is a list option, and the Jellyfin auth header
        // contains commas, so pass a node array, not a string: one entry per
        // line ("Name: value"; highlights send several).
        QList<QByteArray> headers;
        for (const QString &line : httpHeader.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            headers << line.toUtf8();
        std::vector<mpv_node> entries(headers.size());
        for (qsizetype i = 0; i < headers.size(); ++i) {
            entries[i].format = MPV_FORMAT_STRING;
            entries[i].u.string = headers[i].data();
        }
        mpv_node_list list{int(entries.size()), entries.data(), nullptr};
        mpv_node node;
        node.format = MPV_FORMAT_NODE_ARRAY;
        node.u.list = &list;
        mpv_set_property(m_h->mpv, "http-header-fields", MPV_FORMAT_NODE, &node);
    } else {
        // Nothing to send: clear what the last Jellyfin video set, or its
        // access token goes to YouTube's servers.
        mpv_set_property_string(m_h->mpv, "http-header-fields", "");
    }

    // YouTube serves audio as a separate stream. mpv rejects the audio-file
    // option as a runtime property, so queue the URL and attach it with the
    // audio-add command once the file is loaded (see MPV_EVENT_FILE_LOADED).
    m_pendingAudio = audioUrl;
    m_addedExternalAudio = false;

    const QByteArray start = startSeconds > 5 ? QByteArray::number(startSeconds, 'f', 1) : "none";
    mpv_set_property_string(m_h->mpv, "start", start.constData());
    mpv_set_property_string(m_h->mpv, "pause", m_startPaused ? "yes" : "no");

    // The render context is created on the first frame this item renders.
    // If that hasn't happened yet (first playback), load once it exists.
    if (m_renderReady) {
        const QByteArray u = url.toUtf8();
        command({"loadfile", u.constData(), "replace"});
    } else {
        m_pendingUrl = url.toUtf8();
        update();
    }
}

void MpvItem::onRenderContextReady()
{
    m_renderReady = true;
    if (!m_pendingUrl.isEmpty()) {
        const QByteArray u = std::exchange(m_pendingUrl, {});
        command({"loadfile", u.constData(), "replace"});
    }
}

void MpvItem::setAudioTrack(int id)
{
    const QByteArray v = QByteArray::number(id);
    mpv_set_property_string(m_h->mpv, "aid", v.constData());
}

void MpvItem::setSubtitleTrack(int id)
{
    const QByteArray v = id > 0 ? QByteArray::number(id) : QByteArrayLiteral("no");
    mpv_set_property_string(m_h->mpv, "sid", v.constData());
}

QList<MediaTrack> MpvItem::readTracks() const
{
    QList<MediaTrack> tracks;
    mpv_node list;
    if (mpv_get_property(m_h->mpv, "track-list", MPV_FORMAT_NODE, &list) < 0)
        return tracks;
    if (list.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < list.u.list->num; ++i) {
            const mpv_node &n = list.u.list->values[i];
            MediaTrack t;
            t.id = int(nodeInt(n, "id"));
            t.type = nodeString(n, "type");
            t.lang = nodeString(n, "lang");
            t.title = nodeString(n, "title");
            t.codec = nodeString(n, "codec");
            t.channels = int(nodeInt(n, "demux-channel-count"));
            t.isDefault = nodeFlag(n, "default");
            t.forced = nodeFlag(n, "forced");
            t.hearingImpaired = nodeFlag(n, "hearing-impaired");
            t.external = nodeFlag(n, "external");
            t.selected = nodeFlag(n, "selected");
            // External subtitle files can't carry a forced flag; reely puts it in the title.
            if (t.external && t.title.contains(QLatin1String("forced"), Qt::CaseInsensitive))
                t.forced = true;
            tracks << t;
        }
    }
    mpv_free_node_contents(&list);
    return tracks;
}

QVariantList MpvItem::tracksOfType(const QString &type) const
{
    QVariantList out;
    for (const MediaTrack &t : m_tracks)
        if (t.type == type)
            out << t.toVariantMap();
    return out;
}

void MpvItem::addExternalSubtitles()
{
    m_subAddsPending = 0;
    for (const QVariant &v : std::as_const(m_externalSubs)) {
        const QVariantMap s = v.toMap();
        const QByteArray url = s.value("url").toString().toUtf8();
        const QByteArray title = s.value("title").toString().toUtf8();
        const QByteArray lang = s.value("lang").toString().toUtf8();
        // "auto": add the track but don't select it; applyPreferredTracks decides.
        const char *args[] = {"sub-add", url.constData(), "auto", title.constData(), lang.constData(), nullptr};
        if (mpv_command_async(m_h->mpv, ReplySubAdd, args) >= 0)
            ++m_subAddsPending;
    }
    m_externalSubs.clear();
    if (m_subAddsPending == 0)
        applyPreferredTracks();
}

void MpvItem::applyPreferredTracks()
{
    if (m_tracksApplied)
        return;
    m_tracksApplied = true;
    const QList<MediaTrack> tracks = readTracks();
    const RememberedTracks remembered = TrackMemory::load(m_memoryKey);
    const TrackChoice choice = Tracks::choose(tracks, m_prefs, remembered);
    if (choice.audio != TrackChoice::Keep && !m_muted)
        setAudioTrack(choice.audio);
    if (choice.subtitle != TrackChoice::Keep)
        setSubtitleTrack(choice.subtitle);

    auto describe = [&](const QString &type, int id) -> QString {
        for (const MediaTrack &t : tracks)
            if (t.type == type && (id > 0 ? t.id == id : t.selected))
                return t.languageName() + " (" + t.detail() + ")";
        return QStringLiteral("off");
    };
    qInfo("reely: audio: %s, subtitles: %s%s",
          qPrintable(describe("audio", choice.audio)),
          qPrintable(choice.subtitle == TrackChoice::Off ? QStringLiteral("off") : describe("sub", choice.subtitle)),
          remembered.isEmpty() ? "" : " (as picked last time)");
}

void MpvItem::pickAudioTrack(int id)
{
    setAudioTrack(id);
    RememberedTracks r = TrackMemory::load(m_memoryKey);
    for (const MediaTrack &t : readTracks())
        if (t.type == QLatin1String("audio") && t.id == id)
            r.audio = TrackPick::of(t);
    TrackMemory::save(m_memoryKey, r);
}

void MpvItem::pickSubtitleTrack(int id)
{
    setSubtitleTrack(id);
    RememberedTracks r = TrackMemory::load(m_memoryKey);
    r.subtitle = TrackPick::none();
    for (const MediaTrack &t : readTracks())
        if (t.type == QLatin1String("sub") && t.id == id)
            r.subtitle = TrackPick::of(t);
    TrackMemory::save(m_memoryKey, r);
}

void MpvItem::togglePause() { command({"cycle", "pause"}); }

void MpvItem::setPaused(bool paused)
{
    mpv_set_property_string(m_h->mpv, "pause", paused ? "yes" : "no");
}

double MpvItem::frameRate() const
{
    double fps = 0;
    if (mpv_get_property(m_h->mpv, "container-fps", MPV_FORMAT_DOUBLE, &fps) < 0 || fps <= 0)
        mpv_get_property(m_h->mpv, "estimated-vf-fps", MPV_FORMAT_DOUBLE, &fps);
    return fps > 0 ? fps : 0;
}
void MpvItem::seek(double s) { const QByteArray v = QByteArray::number(s); command({"seek", v.constData(), "relative"}); }
void MpvItem::seekTo(double s) { const QByteArray v = QByteArray::number(qMax(0.0, s)); command({"seek", v.constData(), "absolute"}); }
void MpvItem::stop() { m_pendingUrl.clear(); command({"stop"}); }
void MpvItem::cycleAudio() { command({"cycle", "aid"}); }
void MpvItem::cycleSubtitles() { command({"cycle", "sid"}); }

void MpvItem::processEvents()
{
    while (m_h->mpv) {
        mpv_event *ev = mpv_wait_event(m_h->mpv, 0);
        if (ev->event_id == MPV_EVENT_NONE)
            break;

        switch (ev->event_id) {
        case MPV_EVENT_FILE_LOADED:
            m_loggedDecoder = false;
            {
                int audioTracks = 0;
                for (const MediaTrack &t : readTracks())
                    if (t.type == QLatin1String("audio"))
                        ++audioTracks;
                qInfo("reely: file loaded, %d audio track(s)", audioTracks);
            }
            // A separate audio stream (YouTube) goes in first, selected by its
            // track id once it's there; only then the preferences and any
            // subtitles (in the command reply below). Picking tracks before
            // the audio exists left it to mpv's timing whether it was heard.
            if (!m_pendingAudio.isEmpty()) {
                const QByteArray audio = m_pendingAudio.toUtf8();
                m_pendingAudio.clear();
                const char *cmd[] = {"audio-add", audio.constData(), "select", nullptr};
                if (mpv_command_async(m_h->mpv, ReplyAudioAdd, cmd) >= 0) {
                    m_addedExternalAudio = true;
                } else {
                    qWarning("reely: audio-add failed");
                    addExternalSubtitles();
                }
            } else {
                addExternalSubtitles(); // then picks tracks per the user's preferences
            }
            m_active = true;
            emit activeChanged();
            emit started();
            break;

        case MPV_EVENT_VIDEO_RECONFIG: {
            // The decoder is only known once the first frame is out, so log
            // here (once per file), not at FILE_LOADED.
            if (m_loggedDecoder)
                break;
            char *dec = mpv_get_property_string(m_h->mpv, "hwdec-current");
            char *codec = mpv_get_property_string(m_h->mpv, "video-format");
            if (!codec)
                break; // no video yet
            m_loggedDecoder = true;
            qInfo("reely: playing %s, decoder: %s (Qt platform: %s)", codec,
                  dec && *dec && qstrcmp(dec, "no") != 0 ? dec : "software",
                  qPrintable(QGuiApplication::platformName()));
            mpv_free(dec);
            mpv_free(codec);
            break;
        }

        case MPV_EVENT_PLAYBACK_RESTART:
            // The first picture is ready (also when opened paused): shown
            // once it's drawn (onFirstFrameDrawn). Later restarts are seeks,
            // which keep showing the video.
            if (!m_hasFrame) {
                m_h->awaitingFrame = true;
                update();
            }
            break;

        case MPV_EVENT_END_FILE: {
            auto *ef = static_cast<mpv_event_end_file *>(ev->data);
            if (ef->reason == MPV_END_FILE_REASON_ERROR)
                emit errorOccurred(QString::fromUtf8(mpv_error_string(ef->error)));
            // A "redirect" is mpv following a playlist; not the end for us.
            if (ef->reason == MPV_END_FILE_REASON_REDIRECT)
                break;
            m_active = false;
            m_h->awaitingFrame = false;
            setHasFrame(false);
            emit activeChanged();
            emit ended(m_position, ef->reason == MPV_END_FILE_REASON_EOF);
            m_position = 0;
            m_duration = 0;
            emit positionChanged();
            emit durationChanged();
            break;
        }

        case MPV_EVENT_COMMAND_REPLY:
            if (ev->reply_userdata == ReplySubAdd) {
                if (ev->error < 0)
                    qWarning("reely: couldn't load an external subtitle: %s", mpv_error_string(ev->error));
                if (--m_subAddsPending == 0)
                    applyPreferredTracks();
            } else if (ev->reply_userdata == ReplyAudioAdd) {
                if (ev->error < 0) {
                    qWarning("reely: couldn't add the separate audio stream: %s (playing without sound)",
                             mpv_error_string(ev->error));
                } else {
                    // The reply names the new track; select it outright.
                    const auto *reply = static_cast<mpv_event_command *>(ev->data);
                    const mpv_node *id = reply ? nodeValue(reply->result, "track_id") : nullptr;
                    if (id && id->format == MPV_FORMAT_INT64 && !m_muted) {
                        setAudioTrack(int(id->u.int64));
                        qInfo("reely: separate audio stream added as track %d", int(id->u.int64));
                    } else {
                        qInfo("reely: separate audio stream added");
                    }
                }
                addExternalSubtitles(); // now the preferences, with the audio there
            }
            break;

        case MPV_EVENT_PROPERTY_CHANGE: {
            auto *p = static_cast<mpv_event_property *>(ev->data);
            if (ev->reply_userdata == ObsTrackList) {
                m_tracks = readTracks();
                if (m_addedExternalAudio) {
                    int audio = 0;
                    for (const MediaTrack &t : m_tracks)
                        if (t.type == QLatin1String("audio"))
                            ++audio;
                    qInfo("reely: external audio added (%d audio track(s))", audio);
                    m_addedExternalAudio = false;
                }
                emit tracksChanged();
                break;
            }
            if (p->format == MPV_FORMAT_NONE)
                break; // property unavailable (e.g. no file loaded)
            switch (ev->reply_userdata) {
            case ObsTimePos: m_position = *static_cast<double *>(p->data); emit positionChanged(); break;
            case ObsDuration: m_duration = *static_cast<double *>(p->data); emit durationChanged(); break;
            case ObsPause: m_paused = *static_cast<int *>(p->data); emit pausedChanged(); break;
            case ObsBuffering: m_buffering = *static_cast<int *>(p->data); emit bufferingChanged(); break;
            }
            break;
        }

        default:
            break;
        }
    }
}

void MpvItem::onFirstFrameDrawn()
{
    if (m_active)   // not stopped meanwhile
        setHasFrame(true);
}
