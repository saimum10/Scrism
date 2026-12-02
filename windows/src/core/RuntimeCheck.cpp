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
                        : "The bundled program is missing, so the one on PATH is used. Extract "
                          "the package again to restore it.");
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
                ? item("qt-plugins", "Qt plugins", CheckStatus::Ok, "platforms\\qwindows.dll")
                : item("qt-plugins", "Qt plugins", CheckStatus::Missing,
                       "platforms\\qwindows.dll is missing",
                       "The package is damaged or incomplete. Extract the whole zip file again."));
    }

    items.push_back(checkProgram("adb", "adb", f.adbPath, f.adbSource, f.packaged,
                                 "Put adb.exe (with AdbWinApi.dll and AdbWinUsbApi.dll) into the "
                                 "folder of scrism.exe, or add Android platform-tools to PATH."));
    items.push_back(checkProgram("scrcpy", "scrcpy", f.scrcpyPath, f.scrcpySource, f.packaged,
                                 "Put scrcpy.exe with its DLLs into the folder of scrism.exe, or "
                                 "add scrcpy to PATH."));

    // scrcpy pushes this file to the phone. A system scrcpy knows its own copy; a bundled
    // one only has the copy that sits beside it.
    if (!f.scrcpyPath.empty()) {
        if (!f.scrcpyServerPath.empty()) {
            items.push_back(item("scrcpy-server", "scrcpy-server", CheckStatus::Ok,
                                 f.scrcpyServerPath));
        } else if (f.scrcpySource == ProgramSource::Bundled) {
            items.push_back(item("scrcpy-server", "scrcpy-server", CheckStatus::Missing,
                                 "scrcpy-server is missing next to scrcpy.exe",
                                 "The package is damaged or incomplete. Extract the whole zip "
                                 "file again."));
        } else {
            items.push_back(item("scrcpy-server", "scrcpy-server", CheckStatus::Ok,
                                 "scrcpy uses its own copy"));
        }
    }

    if (f.dataDir.empty()) {
        items.push_back(item("data", "Data folder", CheckStatus::Missing,
                             f.dataProblem.empty() ? "no writable folder found" : f.dataProblem,
                             "Extract the package to a folder you can write to (not Program "
                             "Files), or start Scrism with --data-dir <folder>."));
    } else if (f.dataFallback) {
        items.push_back(item("data", "Data folder", CheckStatus::Warning,
                             f.dataDir + " (the folder of scrism.exe is read-only)",
                             "Settings and logs are not stored with the application. Extract it "
                             "to a writable place to keep everything in one folder."));
    } else {
        items.push_back(item("data", "Data folder", CheckStatus::Ok, f.dataDir));
    }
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
