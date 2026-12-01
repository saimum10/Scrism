#pragma once

#include "adb/DeviceInfo.h"

#include <optional>

namespace scrism {

class DeviceManager;
class ScrcpyEnvironment;
class V4l2Monitor;

// What stands in the way of a virtual webcam: everything that stands in the way of camera
// mirroring (cameraBlocker), a scrcpy without --v4l2-sink, video devices not scanned yet,
// and every state of the virtual webcam except Ready (no module, not loaded, no device,
// no permission). Empty when it can start now.
std::optional<Guidance> webcamBlocker(const ScrcpyEnvironment& environment,
                                      const DeviceManager& devices, const V4l2Monitor& monitor);

} // namespace scrism
