#include "TestTone.h"

#include <QMetaObject>
#include <QObject>
#include <QTimer>
#include <mpv/client.h>

namespace {

class Tone : public QObject
{
public:
    Tone(const QString &device, std::function<void(const QString &)> done)
        : m_done(std::move(done))
    {
        m_mpv = mpv_create();
        if (!m_mpv) {
            finish(QStringLiteral("couldn't start the player"));
            return;
        }
        mpv_set_option_string(m_mpv, "vo", "null");
        mpv_set_option_string(m_mpv, "video", "no");
        mpv_set_option_string(m_mpv, "terminal", "no");
        mpv_set_option_string(m_mpv, "config", "no");
        mpv_set_option_string(m_mpv, "audio-device", device.toUtf8().constData());
        mpv_set_option_string(m_mpv, "audio-fallback-to-null", "no");
        mpv_set_option_string(m_mpv, "volume", "80");
        if (mpv_initialize(m_mpv) < 0) {
            finish(QStringLiteral("couldn't start the player"));
            return;
        }
        mpv_set_wakeup_callback(m_mpv, [](void *self) {
            QMetaObject::invokeMethod(static_cast<Tone *>(self), [self] { static_cast<Tone *>(self)->events(); },
                                      Qt::QueuedConnection);
        }, this);
        // Two notes, so it's easy to tell apart from anything else.
        const char *cmd[] = {"loadfile", "av://lavfi:sine=frequency=660:duration=0.8,apad=pad_dur=0.2", nullptr};
        mpv_command(m_mpv, cmd);
        const char *more[] = {"loadfile", "av://lavfi:sine=frequency=880:duration=1.0", "append", nullptr};
        mpv_command(m_mpv, more);
        QTimer::singleShot(10000, this, [this] { finish(QStringLiteral("it didn't finish")); });
    }

    ~Tone() override
    {
        if (m_mpv) {
            mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
            mpv_terminate_destroy(m_mpv);
        }
    }

private:
    void events()
    {
        while (m_mpv) {
            mpv_event *e = mpv_wait_event(m_mpv, 0);
            if (e->event_id == MPV_EVENT_NONE)
                return;
            if (e->event_id == MPV_EVENT_END_FILE) {
                const auto *end = static_cast<mpv_event_end_file *>(e->data);
                if (end->reason == MPV_END_FILE_REASON_ERROR) {
                    finish(QString::fromUtf8(mpv_error_string(end->error)));
                    return;
                }
                ++m_ended;
                if (m_ended >= 2) {
                    finish({});
                    return;
                }
            }
        }
    }

    void finish(const QString &error)
    {
        if (m_finished)
            return;
        m_finished = true;
        if (m_done)
            m_done(error);
        deleteLater();
    }

    mpv_handle *m_mpv = nullptr;
    std::function<void(const QString &)> m_done;
    int m_ended = 0;
    bool m_finished = false;
};

} // namespace

void playTestTone(const QString &device, std::function<void(const QString &error)> done)
{
    new Tone(device, std::move(done));
}
