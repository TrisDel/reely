#pragma once

#include <QQuickAsyncImageProvider>

// Pictures from Immich for QML: "image://moments/<asset id>/thumbnail" (or
// /preview), and "image://moments/person:<id>/thumbnail". Immich wants the
// sign-in with every picture, which an Image can't send; this does, and
// keeps them in ~/.cache/reely/moments/pictures, so they're there next time.
class MomentsImages : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
    static QString cacheFolder();
};
