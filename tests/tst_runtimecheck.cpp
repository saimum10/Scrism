#include "core/RuntimeCheck.h"

#include <QtTest>
#include <algorithm>

using namespace scrism;

namespace {

// A complete, healthy package: everything bundled, window system present.
RuntimeFacts healthy() {
    RuntimeFacts f;
    f.version = "0.9.0";
    f.packaged = true;
    f.qtPlatformPluginFound = true;
    f.adbPath = "/opt/Scrism/bin/adb";
    f.adbSource = ProgramSource::Bundled;
    f.scrcpyPath = "/opt/Scrism/bin/scrcpy";
    f.scrcpySource = ProgramSource::Bundled;
    f.scrcpyServerPath = "/opt/Scrism/share/scrcpy/scrcpy-server";
    f.hasDisplay = true;
    f.sessionType = "wayland";
    f.dataDir = "/opt/Scrism/data";
    f.glibc = "2.41";
    f.v4l2loopbackLoaded = true;
    f.pkexecFound = true;
    return f;
}

const CheckItem* find(const std::vector<CheckItem>& items, const char* id) {
    const auto it = std::find_if(items.begin(), items.end(),
                                 [id](const CheckItem& c) { return c.id == id; });
    return it == items.end() ? nullptr : &*it;
}

} // namespace

class TestRuntimeCheck : public QObject {
    Q_OBJECT
private slots:
    void aHealthyPackageHasNoProblem() {
        const auto items = evaluateRuntime(healthy());
        QVERIFY(!hasBlockingProblem(items));
        for (const CheckItem& c : items) {
            QVERIFY2(c.status == CheckStatus::Ok, c.id.c_str());
            QVERIFY(c.hint.empty());
        }
    }

    void missingAdbOrScrcpyBlocks() {
        RuntimeFacts f = healthy();
        f.adbPath.clear();
        f.adbSource = ProgramSource::None;
        auto items = evaluateRuntime(f);
        QVERIFY(hasBlockingProblem(items));
        QVERIFY(find(items, "adb")->status == CheckStatus::Missing);
        QVERIFY(!find(items, "adb")->hint.empty());
        QVERIFY(find(items, "scrcpy")->status == CheckStatus::Ok);

        f = healthy();
        f.scrcpyPath.clear();
        f.scrcpySource = ProgramSource::None;
        f.scrcpyServerPath.clear();
        items = evaluateRuntime(f);
        QVERIFY(hasBlockingProblem(items));
        QVERIFY(find(items, "scrcpy")->status == CheckStatus::Missing);
        // Without scrcpy there is no server to ask about.
        QVERIFY(find(items, "scrcpy-server") == nullptr);
    }

    void bundledScrcpyNeedsItsServerFile() {
        RuntimeFacts f = healthy();
        f.scrcpyServerPath.clear();
        auto items = evaluateRuntime(f);
        QVERIFY(find(items, "scrcpy-server")->status == CheckStatus::Missing);
        QVERIFY(hasBlockingProblem(items));

        // A scrcpy from the system has its own copy of the file.
        f.scrcpySource = ProgramSource::System;
        f.scrcpyPath = "/usr/bin/scrcpy";
        items = evaluateRuntime(f);
        QVERIFY(find(items, "scrcpy-server")->status == CheckStatus::Ok);
    }

    void aSystemProgramInsideThePackageIsOnlyAWarning() {
        RuntimeFacts f = healthy();
        f.adbSource = ProgramSource::System;
        f.adbPath = "/usr/bin/adb";
        const auto items = evaluateRuntime(f);
        QVERIFY(!hasBlockingProblem(items));
        QVERIFY(find(items, "adb")->status == CheckStatus::Warning);

        // Outside a package (development build) a system adb is the normal case.
        f.packaged = false;
        QVERIFY(find(evaluateRuntime(f), "adb")->status == CheckStatus::Ok);
    }

    void customPathGetsItsOwnAdvice() {
        RuntimeFacts f = healthy();
        f.scrcpySource = ProgramSource::Custom;
        f.scrcpyPath = "/home/me/scrcpy";
        const auto items = evaluateRuntime(f); // keep the vector alive while c points into it
        const CheckItem* c = find(items, "scrcpy");
        QVERIFY(c != nullptr);
        QVERIFY(c->status == CheckStatus::Warning);
        QVERIFY(c->hint.find("Settings") != std::string::npos);
    }

    void qtPluginsAreOnlyCheckedInsideAPackage() {
        RuntimeFacts f = healthy();
        f.qtPlatformPluginFound = false;
        QVERIFY(find(evaluateRuntime(f), "qt-plugins")->status == CheckStatus::Missing);
        f.packaged = false;
        QVERIFY(find(evaluateRuntime(f), "qt-plugins") == nullptr);
    }

    void noWindowSystemBlocks() {
        RuntimeFacts f = healthy();
        f.hasDisplay = false;
        const auto items = evaluateRuntime(f);
        QVERIFY(hasBlockingProblem(items));
        QVERIFY(find(items, "display")->status == CheckStatus::Missing);
    }

    void dataFolderStates() {
        RuntimeFacts f = healthy();
        f.dataDir.clear();
        f.dataProblem = "Cannot write to folder /ro";
        auto items = evaluateRuntime(f);
        QVERIFY(find(items, "data")->status == CheckStatus::Missing);
        QVERIFY(find(items, "data")->detail == "Cannot write to folder /ro");

        f = healthy();
        f.dataDir = "/home/me/.local/share/scrism";
        f.dataFallback = true;
        items = evaluateRuntime(f);
        QVERIFY(find(items, "data")->status == CheckStatus::Warning);
        QVERIFY(!hasBlockingProblem(items));
    }

    void optionalPartsOnlyWarn() {
        RuntimeFacts f = healthy();
        f.v4l2loopbackLoaded = false;
        f.pkexecFound = false;
        f.glibc.clear();
        const auto items = evaluateRuntime(f);
        QVERIFY(!hasBlockingProblem(items));
        QVERIFY(find(items, "v4l2loopback")->status == CheckStatus::Warning);
        QVERIFY(find(items, "pkexec")->status == CheckStatus::Warning);
        QVERIFY(find(items, "glibc")->status == CheckStatus::Warning);
    }

    void reportListsEverythingOrOnlyProblems() {
        RuntimeFacts f = healthy();
        f.v4l2loopbackLoaded = false;
        f.adbPath.clear();
        f.adbSource = ProgramSource::None;
        const auto items = evaluateRuntime(f);

        const std::string all = formatRuntimeReport("0.9.0", items, false);
        QVERIFY(all.rfind("Scrism 0.9.0 runtime check\n", 0) == 0);
        QVERIFY(all.find("[ ok      ] scrcpy") != std::string::npos);
        QVERIFY(all.find("[ MISSING ] adb: not found") != std::string::npos);
        QVERIFY(all.find("[ warning ] v4l2loopback") != std::string::npos);

        const std::string problems = formatRuntimeReport("0.9.0", items, true);
        QVERIFY(problems.find("[ ok") == std::string::npos);
        QVERIFY(problems.find("runtime check") == std::string::npos);
        QVERIFY(problems.find("[ MISSING ] adb") != std::string::npos);
        // The advice is printed under the line it belongs to.
        QVERIFY(problems.find("\n             Put adb into the bin folder") != std::string::npos);
    }

    void aReportWithoutProblemsIsEmptyWhenOnlyProblemsAreWanted() {
        const auto items = evaluateRuntime(healthy());
        QVERIFY(formatRuntimeReport("0.9.0", items, true).empty());
    }
};

QTEST_APPLESS_MAIN(TestRuntimeCheck)
#include "tst_runtimecheck.moc"
