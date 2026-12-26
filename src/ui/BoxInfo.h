#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

// About this box, for QML (the singleton `Box`).
class BoxInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Box)
    QML_SINGLETON

public:
    explicit BoxInfo(QObject *parent = nullptr);

    // The phone remote's address on the local network, like
    // "http://192.168.1.20:8080/", or "" when the web page is off or the
    // box has no network address. Asked fresh each time (DHCP may change it).
    Q_INVOKABLE QString webUrl() const;

    // The web page's sign-in, for the TV's "Connect a phone" screen: whoever
    // holds the remote may see it (and the box's name, NAME.local).
    Q_INVOKABLE QString webUser() const;
    Q_INVOKABLE QString webPassword() const;
    Q_INVOKABLE QString hostName() const;
    Q_INVOKABLE double freeGigabytes() const;                      // left on the box
    // A new random web password, in use at once; every remembered phone is
    // signed out. Returns it.
    Q_INVOKABLE QString newWebPassword();
    // A pairing code for the QR code (valid 10 minutes, see WebServer), ""
    // without the web page; dropPairingCode when the screen closes.
    Q_INVOKABLE QString pairingCode();
    Q_INVOKABLE void dropPairingCode();

    // Whether to play the start-up animation (display/intro in reely.conf,
    // default on; --no-intro skips it).
    Q_INVOKABLE bool introEnabled() const;

    // The best LAN address among these (exposed for the tests): a wired or
    // Wi-Fi interface's private IPv4 address over anything else.
    static QString pickAddress();
};
