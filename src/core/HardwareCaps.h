#pragma once

#include <QString>
#include <QStringList>

// What this machine can decode in hardware, asked from the GPU driver
// through VA-API (the same thing `vainfo` shows). Used to tell Jellyfin what
// to send: files the GPU can't decode get transcoded on the server instead
// of stuttering here.
struct HardwareCaps
{
    QString driver;          // "Intel iHD driver ...", empty if VA-API isn't usable
    bool h264 = false;
    bool hevc = false;       // 8-bit
    bool hevc10 = false;     // 10-bit (HDR content)
    bool vp9 = false;
    bool vp9_10 = false;
    bool av1 = false;        // AV1 Main covers 8 and 10-bit
    bool mpeg2 = false;
    bool vc1 = false;

    bool usable() const { return !driver.isEmpty(); }
    QStringList codecNames() const; // for the startup log

    // Queries the first working /dev/dri render node.
    static HardwareCaps detect();
};
