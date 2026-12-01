#pragma once

#include <QString>

namespace scrism {

// Facts about the running system that the dashboard shows. Everything here is
// read directly from the system; nothing is guessed.
struct SystemInfo {
    QString appVersion;
    QString qtVersion;
    QString kernel;
    QString glibc; // empty on systems without glibc
    bool v4l2loopbackLoaded = false;
};

SystemInfo readSystemInfo();

} // namespace scrism
