#include "RuntimeCheck.h"

namespace scrism {

namespace {

CheckItem item(const char* id, const char* title, CheckStatus status, std::string detail,
               std::string hint = {}) {
    CheckItem c;
    c.id = id;
    c.title = title;
    c.status = status;
    c.detail = std::move(detail);
    c.hint = std::move(hint);
    return c;
}

std::string describe(const std::string& path, ProgramSource source) {
    return path + " (" + toString(source) + ")";
}

// adb and scrcpy are checked the same way: missing is fatal, and inside the package a
// program that is not the bundled one is worth a warning (a Settings override or a damaged
// package), because the package is meant to run without any system install.
CheckItem checkProgram(const char* id, const char* title, const std::string& path,
                       ProgramSource source, bool packaged, const char* missingHint) {
    if (path.empty() || source == ProgramSource::None) {
        return item(id, title, CheckStatus::Missing, "not found", missingHint);
    }
    if (packaged && source != ProgramSource::Bundled) {
        return item(id, title, CheckStatus::Warning,
                    describe(path, source) + ", not the one shipped in the package",
                    source == ProgramSource::Custom
                        ? "The path under Settings overrides the bundled program. Clear it to "
                          "use the bundled one."
                        : "The bundled program is missing or not executable, so the one on PATH "
                          "is used. Extract the package again to restore it.");
    }
    return item(id, title, CheckStatus::Ok, describe(path, source));
}

} // namespace

const char* toString(ProgramSource source) {
    switch (source) {
        case ProgramSource::Custom:
            return "from Settings";
        case ProgramSource::Bundled:
            return "bundled";
        case ProgramSource::System:
            return "from PATH";
        case ProgramSource::None:
            break;
    }
    return "none";
}

std::vector<CheckItem> evaluateRuntime(const RuntimeFacts& f) {
    std::vector<CheckItem> items;

    if (f.packaged) {
        items.push_back(
            f.qtPlatformPluginFound
                ? item("qt-plugins", "Qt plugins", CheckStatus::Ok, "plugins/platforms")
                : item("qt-plugins", "Qt plugins", CheckStatus::Missing,
                       "no Qt platform plugin in plugins/platforms",
                       "The package is damaged or incomplete. Extract it again with tar."));
    }

    items.push_back(checkProgram("adb", "adb", f.adbPath, f.adbSource, f.packaged,
                                 "Put adb into the bin folder next to Scrism, or install it "
                                 "(Debian: sudo apt install adb)."));
    items.push_back(checkProgram("scrcpy", "scrcpy", f.scrcpyPath, f.scrcpySource, f.packaged,
                                 "Put scrcpy into the bin folder next to Scrism, or install it "
                                 "(Debian: sudo apt install scrcpy)."));

    // scrcpy pushes this file to the phone. A system scrcpy knows its own copy; a bundled
    // one only has the copy that sits beside it.
    if (!f.scrcpyPath.empty()) {
        if (!f.scrcpyServerPath.empty()) {
            items.push_back(item("scrcpy-server", "scrcpy-server", CheckStatus::Ok,
                                 f.scrcpyServerPath));
        } else if (f.scrcpySource == ProgramSource::Bundled) {
            items.push_back(item("scrcpy-server", "scrcpy-server", CheckStatus::Missing,
                                 "share/scrcpy/scrcpy-server is missing",
                                 "The package is damaged or incomplete. Extract it again with "
                                 "tar."));
        } else {
            items.push_back(item("scrcpy-server", "scrcpy-server", CheckStatus::Ok,
                                 "scrcpy uses its own copy"));
        }
    }

    if (f.hasDisplay) {
        items.push_back(item("display", "Graphical session", CheckStatus::Ok,
                             f.sessionType.empty() ? "DISPLAY or WAYLAND_DISPLAY is set"
                                                   : f.sessionType));
    } else {
        items.push_back(item("display", "Graphical session", CheckStatus::Missing,
                             "neither DISPLAY nor WAYLAND_DISPLAY is set",
                             "Start Scrism from a desktop session (X11 or Wayland). Over ssh, "
                             "use ssh -X or run it on the desktop itself."));
    }

    if (f.dataDir.empty()) {
        items.push_back(item("data", "Data folder", CheckStatus::Missing,
                             f.dataProblem.empty() ? "no writable folder found" : f.dataProblem,
                             "Extract the package to a folder you can write to, or start Scrism "
                             "with --data-dir <folder>."));
    } else if (f.dataFallback) {
        items.push_back(item("data", "Data folder", CheckStatus::Warning,
                             f.dataDir + " (the folder next to bin is read-only)",
                             "Settings and logs are not stored with the application. Extract it "
                             "to a writable place to keep everything in one folder."));
    } else {
        items.push_back(item("data", "Data folder", CheckStatus::Ok, f.dataDir));
    }

    items.push_back(f.glibc.empty()
                        ? item("glibc", "C library", CheckStatus::Warning,
                               "this system does not use glibc",
                               "The package is built for glibc systems such as Debian, Ubuntu "
                               "and Fedora.")
                        : item("glibc", "C library", CheckStatus::Ok, "glibc " + f.glibc));

    items.push_back(f.v4l2loopbackLoaded
                        ? item("v4l2loopback", "v4l2loopback", CheckStatus::Ok, "module loaded")
                        : item("v4l2loopback", "v4l2loopback", CheckStatus::Warning,
                               "module not loaded (only the virtual webcam needs it)",
                               "Screen and camera mirroring work without it. The Virtual Webcam "
                               "page shows how to install and load it."));

    items.push_back(f.pkexecFound
                        ? item("pkexec", "pkexec", CheckStatus::Ok, "found")
                        : item("pkexec", "pkexec", CheckStatus::Warning,
                               "not found (only needed to load v4l2loopback from the window)",
                               "Install polkit, or load the module in a terminal."));
    return items;
}

bool hasBlockingProblem(const std::vector<CheckItem>& items) {
    for (const CheckItem& c : items) {
        if (c.status == CheckStatus::Missing) {
            return true;
        }
    }
    return false;
}

std::string formatRuntimeReport(const std::string& version, const std::vector<CheckItem>& items,
                                bool onlyProblems) {
    std::string out;
    if (!onlyProblems) {
        out += "Scrism " + version + " runtime check\n";
    }
    for (const CheckItem& c : items) {
        if (onlyProblems && c.status == CheckStatus::Ok) {
            continue;
        }
        const char* tag = c.status == CheckStatus::Ok        ? "[ ok      ] "
                          : c.status == CheckStatus::Warning ? "[ warning ] "
                                                             : "[ MISSING ] ";
        out += tag + c.title + ": " + c.detail + "\n";
        if (!c.hint.empty()) {
            out += "             " + c.hint + "\n";
        }
    }
    return out;
}

} // namespace scrism
