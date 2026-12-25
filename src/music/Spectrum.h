#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>
#include <atomic>
#include <memory>
#include <thread>

// What the equalizer shows: how loud each band of the song is, twenty times
// a second. Measured ahead of time by a second, silent libmpv that decodes
// the song as fast as it can (a few seconds for a whole song), ten minutes
// at a time. The bars are then looked up by the playing position, so they
// stay in step when pausing and skipping.
class Spectrum
{
public:
    static constexpr int kBands = 32;
    static constexpr int kRate = 16000;       // Hz, mono
    static constexpr int kPerSecond = 20;
    static constexpr int kPartSeconds = 600;

    ~Spectrum() { cancel(); }

    // A song starts: forget the last one, begin at `position`.
    void start(const QString &url, const QByteArray &headers, double position = 0);
    void cancel();
    // The bars at this moment, 0..1 each (all 0 where nothing is measured
    // yet). Also gets the next part measured in time.
    QList<qreal> levels(double position);

    // One moment's bars from 1024 samples (kRate).
    static QByteArray measure(const float *samples);
    static constexpr int kWindow = 1024;

private:
    struct Job {
        std::atomic_bool stop{false}, done{false};
        std::thread thread;
        QMutex mutex;
        QByteArray frames;                    // kBands bytes each
    };
    void need(int part);
    static void run(Job *job, QString url, QByteArray headers, int part);

    QString m_url;
    QByteArray m_headers;
    QHash<int, std::shared_ptr<Job>> m_parts;
};
