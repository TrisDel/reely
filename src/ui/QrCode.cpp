#include "QrCode.h"

#include "third_party/qrcodegen/qrcodegen.hpp"

#include <QPainter>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>
#include <stdexcept>

QrCode::QrCode(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
}

std::vector<bool> QrCode::encode(const QString &text, int *size)
{
    *size = 0;
    if (text.isEmpty())
        return {};
    try {
        const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(text.toUtf8().constData(),
                                                                   qrcodegen::QrCode::Ecc::MEDIUM);
        const int n = qr.getSize();
        std::vector<bool> modules(size_t(n) * size_t(n));
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                modules[size_t(y) * size_t(n) + size_t(x)] = qr.getModule(x, y);
        *size = n;
        return modules;
    } catch (const std::exception &) {   // too long for a QR code
        return {};
    }
}

void QrCode::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    m_modules = encode(text, &m_size);
    emit textChanged();
    update();
}

void QrCode::setColor(const QColor &color)
{
    if (color == m_color)
        return;
    m_color = color;
    emit colorChanged();
    update();
}

void QrCode::paint(QPainter *painter)
{
    if (m_size == 0)
        return;
    // Whole device pixels per module: a blurred code scans badly.
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const int px = int(std::min(width(), height()) * dpr) / m_size;
    if (px < 1)
        return;
    const qreal module = px / dpr;
    const qreal side = module * m_size;
    const qreal x0 = std::floor((width() - side) / 2 * dpr) / dpr;
    const qreal y0 = std::floor((height() - side) / 2 * dpr) / dpr;
    painter->setPen(Qt::NoPen);
    painter->setBrush(m_color);
    for (int y = 0; y < m_size; ++y)
        for (int x = 0; x < m_size; ++x)
            if (m_modules[size_t(y) * size_t(m_size) + size_t(x)])
                painter->drawRect(QRectF(x0 + x * module, y0 + y * module, module, module));
}
