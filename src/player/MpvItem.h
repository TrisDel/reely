#pragma once

#include <QQuickFramebufferObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <memory>

#include "Tracks.h"

struct mpv_handle;
struct mpv_render_context;

// libmpv rendered into the Qt Quick scene through mpv's render API.
// mpv does everything media: demuxing, hardware decode (VA-API on Intel),
// subtitles, audio output and passthrough. This item only shows the frames
// and exposes a small, QML-friendly control surface.
class MpvItem : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(MpvPlayer)

    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool buffering READ buffering NOTIFY bufferingChanged)
    // The video now loading has drawn its first picture. Until then the
    // item's surface may still hold the last video's final frame.
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY hasFrameChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    // [{id, label, detail, selected, ...}] for the track panel.
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    // The user's Jellyfin playback settings; see TrackPreferences.
    Q_PROPERTY(QVariantMap preferences READ preferences WRITE setPreferences NOTIFY preferencesChanged)
    // No audio at all (screensaver videos).
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    // Open files paused (the player unpauses once the TV is ready).
    Q_PROPERTY(bool startPaused MEMBER m_startPaused NOTIFY startPausedChanged)
    // Where the viewer's track picks are remembered ("series:<id>", "item:<id>");
    // empty: nothing remembered (screensaver).
    Q_PROPERTY(QString memoryKey MEMBER m_memoryKey NOTIFY memoryKeyChanged)
    // What's playing, in words (the phone remote shows it).
    Q_PROPERTY(QString title MEMBER m_title NOTIFY titleChanged)
    // Its picture (a poster, or a highlight's thumbnail): the phone app shows it.
    Q_PROPERTY(QString artwork MEMBER m_artwork NOTIFY artworkChanged)
    // For going on elsewhere: the library's item, or a video's web page.
    Q_PROPERTY(QString itemId MEMBER m_itemId NOTIFY artworkChanged)
    Q_PROPERTY(QString webPage MEMBER m_webPage NOTIFY artworkChanged)

public:
    // Shared between this item (GUI thread) and its renderer (render thread):
    // the render context must be freed on the render thread, before mpv itself.
    struct Handles {
        mpv_handle *mpv = nullptr;
        mpv_render_context *gl = nullptr;
        // The new video's first picture is ready: once the renderer has
        // drawn it, the item says so (hasFrame).
        std::atomic_bool awaitingFrame{false};
        ~Handles();
    };

    explicit MpvItem(QQuickItem *parent = nullptr);
    ~MpvItem() override;

    Renderer *createRenderer() const override;

    bool active() const { return m_active; }
    bool paused() const { return m_paused; }
    bool buffering() const { return m_buffering; }
    bool hasFrame() const { return m_hasFrame; }
    double position() const { return m_position; }
    double duration() const { return m_duration; }
    QVariantList audioTracks() const { return tracksOfType(QStringLiteral("audio")); }
    QVariantList subtitleTracks() const { return tracksOfType(QStringLiteral("sub")); }
    QVariantMap preferences() const { return m_prefs.toVariantMap(); }
    void setPreferences(const QVariantMap &prefs);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);

    // externalSubtitles: [{url, title, lang}] subtitle files that sit next to
    // the video on the server; added as extra tracks once the file is open.
    // audioUrl: a separate audio stream for this source (YouTube serves them
    // apart); empty = the container carries audio itself.
    Q_INVOKABLE void play(const QString &url, const QString &httpHeader, double startSeconds,
                          const QVariantList &externalSubtitles = {}, const QString &audioUrl = {},
                          double hlsBitrate = 0,      // of a playlist's versions, the best up to this (0: the best)
                          double from = 0, double to = 0);
    // from, to: only this part of the file (to 0: until its end). It's a film
    // of its own then: startSeconds, position, duration and seeking count
    // from where it begins.
    Q_INVOKABLE void setAudioTrack(int id);
    Q_INVOKABLE void setSubtitleTrack(int id); // 0 = off
    // The viewer picked a track (track panel): select it and remember it.
    Q_INVOKABLE void pickAudioTrack(int id);
    Q_INVOKABLE void pickSubtitleTrack(int id); // 0 = off
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void setPaused(bool paused);
    // The video's frame rate (from the file), 0 if unknown.
    Q_INVOKABLE double frameRate() const;
    Q_INVOKABLE void seek(double relativeSeconds);
    // To a time (precise; relative steps land on keyframes, like a remote's).
    Q_INVOKABLE void seekTo(double seconds);
    Q_INVOKABLE void audioOptionsChanged();        // reely.conf's [audio]: use it from now on
    Q_INVOKABLE void stop();
    Q_INVOKABLE void cycleAudio();
    Q_INVOKABLE void cycleSubtitles();

signals:
    void activeChanged();
    void pausedChanged();
    void bufferingChanged();
    void hasFrameChanged();
    void positionChanged();
    void durationChanged();
    void started();
    void ended(double lastPosition, bool reachedEnd);
    void errorOccurred(const QString &message);
    void tracksChanged();
    void preferencesChanged();
    void mutedChanged();
    void startPausedChanged();
    void memoryKeyChanged();
    void titleChanged();
    void artworkChanged();

private slots:
    void processEvents();
    void onRenderContextReady();
    void onFirstFrameDrawn();
    void applyAudioLevel();
    void updateSleepBlock();

private:
    void command(std::initializer_list<const char *> args);
    QList<MediaTrack> readTracks() const;
    QVariantList tracksOfType(const QString &type) const;
    void addExternalSubtitles();
    void applyPreferredTracks();

    std::shared_ptr<Handles> m_h;
    bool m_renderReady = false;  // mpv can't open its video output before this
    QByteArray m_pendingUrl;     // a play() that arrived before the render context
    bool m_loggedDecoder = false;
    QList<MediaTrack> m_tracks;
    TrackPreferences m_prefs;
    QString m_pendingAudio;        // separate audio stream, added once the file is loaded
    bool m_addedExternalAudio = false;
    QVariantList m_externalSubs;  // for the file being opened
    int m_subAddsPending = 0;
    bool m_tracksApplied = false;
    bool m_muted = false;
    bool m_active = false;
    bool m_paused = false;
    bool m_startPaused = false;
    QString m_memoryKey;
    QString m_title;
    QString m_artwork;
    double partLength(double file) const;
    double m_from = 0, m_to = 0;
    QString m_itemId, m_webPage;
    bool m_buffering = false;
    bool m_hasFrame = false;
    void setHasFrame(bool on) { if (m_hasFrame != on) { m_hasFrame = on; emit hasFrameChanged(); } }
    double m_position = 0;
    double m_duration = 0;
};
