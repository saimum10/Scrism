#include "Diagnostics.h"

#include "AppInfo.h"

#include <QSysInfo>
#include <QtGlobal>

namespace scrism {

SystemInfo readSystemInfo() {
    SystemInfo info;
    info.appVersion = QString::fromLatin1(kAppVersion);
    info.qtVersion = QString::fromLatin1(qVersion());
    info.kernel = QSysInfo::kernelVersion();
    info.osName = QSysInfo::prettyProductName();
    return info;
}

} // namespace scrism
