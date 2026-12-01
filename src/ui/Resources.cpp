#include "Resources.h"

#include <QtCore/QtGlobal>

// Q_INIT_RESOURCE must be used outside any namespace.
void scrismInitResources() {
    Q_INIT_RESOURCE(resources);
}
