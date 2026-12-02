#pragma once

#include "adb/DeviceInfo.h"

#include <optional>

namespace scrism {

class DeviceManager;
class ScrcpyEnvironment;

// What stands in the way of anything that needs the phone's camera (listing the
// cameras, mirroring): scrcpy not checked yet or not usable, a scrcpy older than
// 2.2, no phone selected, the phone not online, or an Android older than 12.
// Empty when the camera can be used now. Shared by CameraSession and CameraLister.
std::optional<Guidance> cameraBlocker(const ScrcpyEnvironment& environment,
                                      const DeviceManager& devices);

} // namespace scrism
