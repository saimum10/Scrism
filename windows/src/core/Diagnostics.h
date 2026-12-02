#pragma once

#include <QString>

namespace scrism {

// Facts about the running system that the dashboard shows. Everything here is
// read directly from the system; nothing is guessed.
struct SystemInfo {
    QString appVersion;
    QString qtVersion;
    QString kernel;
    QString osName; // for example "Windows 11 Version 23H2"
};

SystemInfo readSystemInfo();

} // namespace scrism
