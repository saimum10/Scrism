#include "Diagnostics.h"

#include "AppInfo.h"

#include <QFileInfo>
#include <QSysInfo>
#include <QtGlobal>

#ifdef __GLIBC__
#include <gnu/libc-version.h>
#endif

namespace scrism {

SystemInfo readSystemInfo() {
    SystemInfo info;
    info.appVersion = QString::fromLatin1(kAppVersion);
    info.qtVersion = QString::fromLatin1(qVersion());
    info.kernel = QSysInfo::kernelVersion();
#ifdef __GLIBC__
    info.glibc = QString::fromLatin1(gnu_get_libc_version());
#endif
    info.v4l2loopbackLoaded = QFileInfo::exists(QStringLiteral("/sys/module/v4l2loopback"));
    return info;
}

} // namespace scrism
