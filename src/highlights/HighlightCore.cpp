#include "HighlightCore.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

namespace Highlights {

QVariantMap parseStreams(const QByteArray &json)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.isEmpty())
        return {};
    // Merged formats (video + audio) are listed under requested_formats;
    // a single stream has its URL at the top level.
    QJsonObject video = root, audio;
    const QJsonArray parts = root.value(QStringLiteral("requested_formats")).toArray();
    if (!parts.isEmpty()) {
        video = parts.at(0).toObject();
        if (parts.size() > 1)
            audio = parts.at(1).toObject();
    }
    const QString url = video.value(QStringLiteral("url")).toString();
    if (!url.startsWith(QLatin1String("https://")) && !url.startsWith(QLatin1String("http://")))
        return {};

    QJsonObject headers = video.value(QStringLiteral("http_headers")).toObject();
    if (headers.isEmpty())
        headers = root.value(QStringLiteral("http_headers")).toObject();
    QStringList lines;
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        static const QRegularExpression name(QStringLiteral("^[A-Za-z0-9-]{1,64}$"));
        QString value = it.value().toString();
        value.remove(QLatin1Char('\r'));
        value.remove(QLatin1Char('\n'));
        if (name.match(it.key()).hasMatch() && !value.isEmpty() && value.size() <= 1000)
            lines << it.key() + QStringLiteral(": ") + value;
    }
    QString audioUrl = audio.value(QStringLiteral("url")).toString();
    if (!audioUrl.startsWith(QLatin1String("http")))
        audioUrl.clear();
    return {{QStringLiteral("url"), url}, {QStringLiteral("audioUrl"), audioUrl},
            {QStringLiteral("headers"), lines.join(QLatin1Char('\n'))}};
}

} // namespace Highlights
