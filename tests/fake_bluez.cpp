// fake_bluez: the stand-in on its own, for trying the settings on a desk:
//   dbus-run-session sh -c 'fake_bluez & REEL_BLUEZ_BUS=session reely'
#include "fake_bluez.h"
#include <QCoreApplication>
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    FakeBluez bluez;
    bluez.delay = 700;
    return app.exec();
}
