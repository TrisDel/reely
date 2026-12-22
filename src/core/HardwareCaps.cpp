#include "HardwareCaps.h"

#include <QDir>

#include <fcntl.h>
#include <unistd.h>
#include <va/va.h>
#include <va/va_drm.h>

#include <vector>

QStringList HardwareCaps::codecNames() const
{
    QStringList n;
    if (h264) n << "H.264";
    if (hevc) n << (hevc10 ? "HEVC (incl. 10-bit)" : "HEVC (8-bit only)");
    if (vp9) n << (vp9_10 ? "VP9 (incl. 10-bit)" : "VP9");
    if (av1) n << "AV1";
    if (mpeg2) n << "MPEG-2";
    if (vc1) n << "VC-1";
    return n;
}

HardwareCaps HardwareCaps::detect()
{
    HardwareCaps caps;
    const QStringList nodes = QDir("/dev/dri").entryList({"renderD*"}, QDir::System, QDir::Name);
    for (const QString &node : nodes) {
        const int fd = ::open(QByteArray("/dev/dri/" + node.toLatin1()).constData(), O_RDWR | O_CLOEXEC);
        if (fd < 0)
            continue;
        VADisplay dpy = vaGetDisplayDRM(fd);
        // libva prints its own info lines; keep the console quiet.
        vaSetInfoCallback(dpy, [](void *, const char *) {}, nullptr);
        int major = 0, minor = 0;
        if (!dpy || vaInitialize(dpy, &major, &minor) != VA_STATUS_SUCCESS) {
            ::close(fd);
            continue;
        }

        std::vector<VAProfile> profiles(size_t(vaMaxNumProfiles(dpy)));
        int count = 0;
        vaQueryConfigProfiles(dpy, profiles.data(), &count);
        auto canDecode = [&](VAProfile p) {
            std::vector<VAEntrypoint> eps(size_t(vaMaxNumEntrypoints(dpy)));
            int n = 0;
            if (vaQueryConfigEntrypoints(dpy, p, eps.data(), &n) != VA_STATUS_SUCCESS)
                return false;
            for (int i = 0; i < n; ++i)
                if (eps[size_t(i)] == VAEntrypointVLD)
                    return true;
            return false;
        };
        for (int i = 0; i < count; ++i) {
            const VAProfile p = profiles[size_t(i)];
            if (!canDecode(p))
                continue;
            switch (p) {
            case VAProfileH264Main:
            case VAProfileH264High:
            case VAProfileH264ConstrainedBaseline: caps.h264 = true; break;
            case VAProfileHEVCMain: caps.hevc = true; break;
            case VAProfileHEVCMain10: caps.hevc10 = true; break;
            case VAProfileVP9Profile0: caps.vp9 = true; break;
            case VAProfileVP9Profile2: caps.vp9_10 = true; break;
            case VAProfileAV1Profile0: caps.av1 = true; break;
            case VAProfileMPEG2Main:
            case VAProfileMPEG2Simple: caps.mpeg2 = true; break;
            case VAProfileVC1Advanced:
            case VAProfileVC1Main: caps.vc1 = true; break;
            default: break;
            }
        }
        caps.driver = QString::fromUtf8(vaQueryVendorString(dpy));
        vaTerminate(dpy);
        ::close(fd);
        if (caps.h264 || caps.hevc || caps.av1)
            break; // found the GPU that decodes video
        caps = {};
    }
    return caps;
}
