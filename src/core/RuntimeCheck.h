#pragma once

#include <string>
#include <vector>

namespace scrism {

// The start-up dependency check of the portable package. It works on plain facts that the
// caller has already read from the system, so the rules can be tested without a display, a
// phone or an installed scrcpy. Nothing in here touches the file system or the environment.

enum class ProgramSource { None, Custom, Bundled, System };
enum class CheckStatus {
    Ok,
    Warning, // something is limited (for example the virtual webcam), Scrism still starts
    Missing, // Scrism cannot work or cannot start
};

struct RuntimeFacts {
    std::string version;

    // True when lib/ and plugins/ sit next to bin/, i.e. this is the extracted package and
    // not a development build or a system install.
    bool packaged = false;
    bool qtPlatformPluginFound = false; // only looked at when packaged

    std::string adbPath;
    ProgramSource adbSource = ProgramSource::None;
    std::string scrcpyPath;
    ProgramSource scrcpySource = ProgramSource::None;
    std::string scrcpyServerPath; // empty = not found next to scrcpy

    bool hasDisplay = false;      // DISPLAY or WAYLAND_DISPLAY is set
    std::string sessionType;      // "wayland", "x11" or "" when unknown

    std::string dataDir;          // empty = no usable data folder
    bool dataFallback = false;    // the folder next to bin/ was not writable
    std::string dataProblem;

    std::string glibc;            // empty when the system does not use glibc
    bool v4l2loopbackLoaded = false;
    bool pkexecFound = false;
};

struct CheckItem {
    std::string id;     // stable name: "adb", "scrcpy", "display", ...
    std::string title;  // short label for the report
    CheckStatus status = CheckStatus::Ok;
    std::string detail; // one line: what was found, or what is wrong
    std::string hint;   // what to do; empty when status is Ok

    bool operator==(const CheckItem&) const = default;
};

std::vector<CheckItem> evaluateRuntime(const RuntimeFacts& facts);

// True when at least one item is Missing: the launcher shows the report and does not open
// the window.
bool hasBlockingProblem(const std::vector<CheckItem>& items);

// Plain text, one block per item. With onlyProblems the Ok items are left out.
std::string formatRuntimeReport(const std::string& version, const std::vector<CheckItem>& items,
                                bool onlyProblems);

const char* toString(ProgramSource source);

} // namespace scrism
