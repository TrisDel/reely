#pragma once

#include <QString>
#include <functional>

// A two-second tone on one audio output, with its own small libmpv player
// (no picture): the web page's Sound check. done(error) comes on the main
// thread when it's over; error is empty if it played.
void playTestTone(const QString &device, std::function<void(const QString &error)> done);
