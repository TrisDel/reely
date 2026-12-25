#include "Spectrum.h"

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryFile>
#include <algorithm>
#include <cmath>
#include <complex>
#include <mpv/client.h>
#include <numbers>
#include <vector>

namespace {

constexpr double kLowHz = 50, kHighHz = 7500;

void fft(std::vector<std::complex<float>> &a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<float> step = std::polar(1.0f, -2 * std::numbers::pi_v<float> / float(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w = 1;
            for (size_t k = 0; k < len / 2; ++k, w *= step) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

} // namespace

QByteArray Spectrum::measure(const float *samples)
{
    static const std::vector<float> window = [] {
        std::vector<float> w(kWindow);
        for (int i = 0; i < kWindow; ++i)
            w[size_t(i)] = 0.5f - 0.5f * std::cos(2 * std::numbers::pi_v<float> * float(i) / float(kWindow - 1));
        return w;
    }();
    std::vector<std::complex<float>> a(kWindow);
    for (size_t i = 0; i < kWindow; ++i)
        a[i] = samples[i] * window[i];
    fft(a);
    const auto loudness = [&](int bin) { return std::abs(a[size_t(bin)]) / (kWindow / 4.0f); };   // 1 = a full-scale tone
    QByteArray out(kBands, '\0');
    for (int b = 0; b < kBands; ++b) {
        const double lo = kLowHz * std::pow(kHighHz / kLowHz, double(b) / kBands);
        const double hi = kLowHz * std::pow(kHighHz / kLowHz, double(b + 1) / kBands);
        const int first = std::max(1, int(std::floor(lo * kWindow / kRate)));
        const int last = std::max(first, int(std::floor(hi * kWindow / kRate)));
        float peak = 0;
        for (int k = first; k <= last && k < kWindow / 2; ++k)
            peak = std::max(peak, loudness(k));
        // Music gets quieter towards the high notes: lifted, so every bar moves.
        const double db = 20 * std::log10(std::max(peak, 1e-6f)) + 18.0 * b / kBands;
        out[b] = char(uchar(std::clamp((db + 54) / 54, 0.0, 1.0) * 255));
    }
    return out;
}

void Spectrum::run(Job *job, QString url, QByteArray headers, int part)
{
    QTemporaryFile pcm(QDir::tempPath() + QStringLiteral("/reely-music-XXXXXX"));
    mpv_handle *mpv = pcm.open() ? mpv_create() : nullptr;
    if (!mpv) {
        job->done = true;
        return;
    }
    const auto opt = [&](const char *name, const QByteArray &value) { mpv_set_option_string(mpv, name, value.constData()); };
    opt("config", "no");
    opt("terminal", "no");
    opt("ytdl", "no");
    opt("load-scripts", "no");
    opt("video", "no");
    opt("sid", "no");
    opt("ao", "pcm");
    opt("ao-pcm-file", pcm.fileName().toUtf8());
    opt("ao-pcm-waveheader", "no");
    opt("audio-format", "s16");
    opt("audio-channels", "mono");
    opt("audio-samplerate", QByteArray::number(kRate));
    opt("ad-lavc-threads", "1");
    opt("demuxer-max-bytes", "8MiB");
    if (part > 0)
        opt("start", QByteArray::number(part * kPartSeconds));
    opt("length", QByteArray::number(kPartSeconds));
    opt("http-header-fields", headers);
    const QByteArray address = url.toUtf8();
    const char *load[] = {"loadfile", address.constData(), nullptr};
    if (mpv_initialize(mpv) < 0 || mpv_command(mpv, load) < 0) {
        mpv_terminate_destroy(mpv);
        job->done = true;
        return;
    }
    QFile in(pcm.fileName());
    (void) in.open(QIODevice::ReadOnly);
    std::vector<float> samples;          // what isn't measured yet
    constexpr size_t hop = kRate / kPerSecond;
    const auto take = [&] {
        const QByteArray raw = in.read(4 * 1024 * 1024);
        const auto *s = reinterpret_cast<const qint16 *>(raw.constData());
        for (qsizetype i = 0; i < raw.size() / 2; ++i)
            samples.push_back(float(s[i]) / 32768.0f);
        QByteArray fresh;
        size_t at = 0;
        for (; at + kWindow <= samples.size(); at += hop)
            fresh += measure(samples.data() + at);
        samples.erase(samples.begin(), samples.begin() + long(std::min(at, samples.size())));
        if (!fresh.isEmpty()) {
            const QMutexLocker lock(&job->mutex);
            job->frames += fresh;
        }
        return raw.size() > 1;
    };
    while (!job->stop) {
        const mpv_event *e = mpv_wait_event(mpv, 0.1);
        if (e->event_id == MPV_EVENT_END_FILE || e->event_id == MPV_EVENT_SHUTDOWN)
            break;
        take();
    }
    mpv_terminate_destroy(mpv);          // also writes the last samples
    while (!job->stop && take()) { }
    job->done = true;
}

void Spectrum::need(int part)
{
    if (m_parts.contains(part) || m_url.isEmpty())
        return;
    // One at a time: it's the box's processor too.
    for (const auto &j : std::as_const(m_parts))
        if (!j->done)
            return;
    auto job = std::make_shared<Job>();
    job->thread = std::thread(&Spectrum::run, job.get(), m_url, m_headers, part);
    m_parts.insert(part, job);
}

void Spectrum::start(const QString &url, const QByteArray &headers, double position)
{
    cancel();
    m_url = url;
    m_headers = headers;
    need(int(position) / kPartSeconds);
}

void Spectrum::cancel()
{
    for (const auto &j : std::as_const(m_parts))
        j->stop = true;
    for (const auto &j : std::as_const(m_parts))
        if (j->thread.joinable())
            j->thread.join();
    m_parts.clear();
    m_url.clear();
}

QList<qreal> Spectrum::levels(double position)
{
    QList<qreal> out(kBands, 0.0);
    const int part = std::max(0, int(position)) / kPartSeconds;
    need(part);
    if (position > (part + 1) * kPartSeconds - 60)
        need(part + 1);
    const auto job = m_parts.value(part);
    if (!job)
        return out;
    const double at = std::max(0.0, position - part * kPartSeconds) * kPerSecond;
    const qsizetype i = qsizetype(at);
    const QMutexLocker lock(&job->mutex);
    if ((i + 1) * kBands > job->frames.size())
        return out;
    const bool more = (i + 2) * kBands <= job->frames.size();
    for (int b = 0; b < kBands; ++b) {
        const qreal a = uchar(job->frames[i * kBands + b]) / 255.0;
        const qreal z = more ? uchar(job->frames[(i + 1) * kBands + b]) / 255.0 : a;
        out[b] = a + (z - a) * (at - double(i));
    }
    return out;
}
