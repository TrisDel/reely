#pragma once

#include <QColor>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>
#include <vector>

// A QR code of `text`, drawn crisp: whole pixels per module, centred in the
// item (leave a light margin around it in QML: the quiet zone).
class QrCode : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    // Modules across (0 when there's no code).
    Q_PROPERTY(int modules READ modules NOTIFY textChanged)

public:
    explicit QrCode(QQuickItem *parent = nullptr);

    QString text() const { return m_text; }
    void setText(const QString &text);
    QColor color() const { return m_color; }
    void setColor(const QColor &color);
    int modules() const { return m_size; }

    void paint(QPainter *painter) override;

    // The modules of `text` (row by row, true = dark) and its size; empty
    // when it can't be encoded. For the tests.
    static std::vector<bool> encode(const QString &text, int *size);

signals:
    void textChanged();
    void colorChanged();

private:
    QString m_text;
    QColor m_color = QColor(0x0b, 0x0c, 0x0f);
    std::vector<bool> m_modules;
    int m_size = 0;
};
