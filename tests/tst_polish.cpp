#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"
#include "core/AppPaths.h"
#include "core/Logger.h"
#include "core/SettingsStore.h"
#include "scrcpy/ScreenSession.h"
#include "ui/MainWindow.h"
#include "ui/Sidebar.h"
#include "ui/Theme.h"
#include "ui/pages/DashboardPage.h"
#include "ui/pages/LogPage.h"
#include "ui/widgets/ElidedLabel.h"
#include "ui/widgets/ProblemBanner.h"
#include "ui/widgets/QrCodeView.h"
#include "ui/widgets/SessionStrip.h"
#include "ui/widgets/StatusBadge.h"
#include "ui/widgets/StatusDot.h"

#include <QApplication>
#include <QClipboard>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QtTest>

using namespace scrism;

namespace {

// Everything a main window needs, kept together for one test.
struct Fixture {
    QTemporaryDir tmp;
    AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
    Logger logger;
    SettingsStore store{paths.configFile};
    Theme theme{*qApp};
    AdbClient adb;
    DeviceManager devices{adb};
    MainWindow window{(store.load(), paths), store, logger, (theme.setMode(ThemeMode::Light), theme), devices};
};

} // namespace

class TestPolish : public QObject {
    Q_OBJECT
private slots:
    // ---- widgets ------------------------------------------------------------------------

    void statusDotColorsFollowTheKind() {
        StatusDot dot;
        QCOMPARE(dot.kind(), StatusDot::Kind::None);
        QCOMPARE(dot.currentColor(), QColor(Qt::transparent));
        dot.setKind(StatusDot::Kind::Ok);
        QCOMPARE(dot.currentColor(), dot.okColor());
        dot.setKind(StatusDot::Kind::Error);
        QCOMPARE(dot.currentColor(), dot.errorColor());
        dot.setErrorColor(QColor("#123456"));
        QCOMPARE(dot.currentColor(), QColor("#123456"));
        dot.setKind(StatusDot::Kind::Busy);
        QCOMPARE(dot.currentColor(), dot.busyColor());
        dot.setKind(StatusDot::Kind::Idle);
        QCOMPARE(dot.currentColor(), dot.idleColor());
    }

    void elidedLabelCutsLongTextAndKeepsTheFullText() {
        ElidedLabel label;
        const QString text = "Pixel 7 Pro with a very long name that does not fit anywhere";
        label.setText(text);
        label.resize(90, 24);
        label.show();
        QVERIFY(QTest::qWaitForWindowExposed(&label));
        QVERIFY(label.shownText().endsWith(QString::fromUtf8("\u2026")));
        QVERIFY(label.shownText().size() < text.size());
        QCOMPARE(label.text(), text);
        QCOMPARE(label.toolTip(), text);
        label.resize(800, 24);
        QTRY_VERIFY(label.toolTip().isEmpty());
        QCOMPARE(label.shownText(), text);
        QVERIFY(label.minimumSizeHint().width() < 60); // never forces the window wider
    }

    void qrCodeViewEncodesTheTextWithFinderPatterns() {
        QrCodeView view;
        QCOMPARE(view.moduleCount(), 0); // nothing to show yet
        view.setText("WIFI:T:ADB;S:scrism-AbCd234567;P:xY7mK2pQ9nRt;;");
        const int n = view.moduleCount();
        QVERIFY(n >= 21 && n <= 57 && (n - 21) % 4 == 0);
        // The three corner squares of every QR code: dark ring, light ring, dark center.
        for (const QPoint corner : {QPoint(0, 0), QPoint(n - 7, 0), QPoint(0, n - 7)}) {
            QVERIFY(view.isDark(corner.x(), corner.y()));
            QVERIFY(view.isDark(corner.x() + 6, corner.y() + 6));
            QVERIFY(!view.isDark(corner.x() + 1, corner.y() + 1));
            QVERIFY(view.isDark(corner.x() + 3, corner.y() + 3));
        }
        view.resize(300, 300);
        const QImage image = view.grab().toImage();
        const int total = n + 8; // the quiet zone is four modules on each side
        const int scale = 300 / total;
        const int origin = (300 - total * scale) / 2;
        QCOMPARE(image.pixelColor(origin + scale / 2, origin + scale / 2), QColor(Qt::white));
        const int first = origin + 4 * scale + scale / 2; // middle of the first module
        QCOMPARE(image.pixelColor(first, first), QColor(Qt::black));
        view.setText(QString(5000, 'x')); // too long for a QR code
        QCOMPARE(view.moduleCount(), 0);
        view.setText(QString());
        QCOMPARE(view.moduleCount(), 0);
    }

    void statusBadgeKeepsItsKindWhenNothingChanged() {
        StatusBadge badge;
        badge.setStatus("Running", StatusBadge::Kind::Ok);
        QCOMPARE(badge.property("kind").toString(), QString("ok"));
        badge.setStatus("Still running", StatusBadge::Kind::Ok);
        QCOMPARE(badge.text(), QString("Still running"));
        QCOMPARE(badge.property("kind").toString(), QString("ok"));
        badge.setStatus("Failed", StatusBadge::Kind::Error);
        QCOMPARE(badge.property("kind").toString(), QString("error"));
    }

    void problemBannerShowsAndDismisses() {
        ProblemBanner banner;
        QVERIFY(!banner.isActive());
        QVERIFY(banner.title().isEmpty());
        QSignalSpy dismissed(&banner, &ProblemBanner::dismissed);
        QSignalSpy action(&banner, &ProblemBanner::actionRequested);
        QSignalSpy copy(&banner, &ProblemBanner::copyReportRequested);

        banner.dismiss(); // nothing showing: no signal
        QCOMPARE(dismissed.count(), 0);

        banner.showProblem("scrcpy crashed.", "Cause\nWhat to do", ProblemBanner::Kind::Error,
                           "Show details");
        QVERIFY(banner.isActive());
        QCOMPARE(banner.title(), QString("scrcpy crashed."));
        QCOMPARE(banner.property("kind").toString(), QString("error"));
        QTest::mouseClick(banner.findChild<QPushButton*>("ProblemAction"), Qt::LeftButton);
        QCOMPARE(action.count(), 1);
        QTest::mouseClick(banner.findChild<QPushButton*>("ProblemCopy"), Qt::LeftButton);
        QCOMPARE(copy.count(), 1);

        banner.showProblem("Closed unexpectedly", QString(), ProblemBanner::Kind::Warning);
        QCOMPARE(banner.property("kind").toString(), QString("warning"));
        QVERIFY(banner.findChild<QPushButton*>("ProblemAction")->isHidden()); // no action text

        QTest::mouseClick(banner.findChild<QPushButton*>("ProblemClose"), Qt::LeftButton);
        QVERIFY(!banner.isActive());
        QCOMPARE(dismissed.count(), 1);
    }

    void sessionStripHoldsThreeIndicators() {
        SessionStrip strip;
        QCOMPARE(strip.kind(SessionStrip::Screen), StatusDot::Kind::Idle);
        strip.setKind(SessionStrip::Camera, StatusDot::Kind::Ok, "Running");
        QCOMPARE(strip.kind(SessionStrip::Camera), StatusDot::Kind::Ok);
        QCOMPARE(strip.kind(SessionStrip::Webcam), StatusDot::Kind::Idle);
        strip.setKind(SessionStrip::SessionCount, StatusDot::Kind::Ok, ""); // out of range: ignored
    }

    // ---- sidebar -------------------------------------------------------------------------

    void sidebarCompactModeShowsOnlyIcons() {
        QApplication* app = qApp;
        Theme theme(*app);
        theme.setMode(ThemeMode::Light);
        Sidebar bar({{"Dashboard", "dashboard"}, {"Screen", "screen"}, {"Logs", "logs"}}, "0.8.0",
                    theme);
        bar.show();
        QCOMPARE(bar.width(), int(Sidebar::kWideWidth));
        const auto buttons = bar.findChildren<QPushButton*>("NavButton");
        QCOMPARE(buttons[1]->text(), QString("Screen"));

        bar.setCompact(true);
        QVERIFY(bar.isCompact());
        QCOMPARE(bar.width(), int(Sidebar::kCompactWidth));
        QCOMPARE(buttons[1]->text(), QString());
        QCOMPARE(buttons[1]->toolTip(), QString("Screen"));
        QCOMPARE(buttons[1]->accessibleName(), QString("Screen"));

        bar.setCompact(false);
        QCOMPARE(bar.width(), int(Sidebar::kWideWidth));
        QCOMPARE(buttons[1]->text(), QString("Screen"));
        QVERIFY(buttons[1]->toolTip().isEmpty());
    }

    void sidebarIndicatorsAppearAndGo() {
        Theme theme(*qApp);
        theme.setMode(ThemeMode::Light);
        Sidebar bar({{"Dashboard", "dashboard"}, {"Screen", "screen"}}, "0.8.0", theme);
        bar.show();
        QCOMPARE(bar.indicator(1), StatusDot::Kind::None);
        bar.setIndicator(1, StatusDot::Kind::Ok, "Running");
        QCOMPARE(bar.indicator(1), StatusDot::Kind::Ok);
        QCOMPARE(bar.findChildren<QPushButton*>("NavButton")[1]->toolTip(), QString("Running"));
        bar.setCompact(true);
        bar.setIndicator(1, StatusDot::Kind::Error, "Failed");
        QCOMPARE(bar.findChildren<QPushButton*>("NavButton")[1]->toolTip(),
                 QString("Screen: Failed"));
        bar.setIndicator(1, StatusDot::Kind::None);
        QCOMPARE(bar.indicator(1), StatusDot::Kind::None);
        bar.setIndicator(9, StatusDot::Kind::Ok); // out of range: ignored
    }

    void sidebarArrowKeysMoveThroughTheItems() {
        Theme theme(*qApp);
        theme.setMode(ThemeMode::Light);
        Sidebar bar({{"A", "dashboard"}, {"B", "screen"}, {"C", "logs"}}, "0.8.0", theme);
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        bar.setCurrentIndex(0);
        QSignalSpy changed(&bar, &Sidebar::currentChanged);
        auto buttons = bar.findChildren<QPushButton*>("NavButton");
        QTest::keyClick(buttons[0], Qt::Key_Down);
        QCOMPARE(bar.currentIndex(), 1);
        QCOMPARE(changed.count(), 1);
        QTest::keyClick(buttons[1], Qt::Key_End);
        QCOMPARE(bar.currentIndex(), 2);
        QTest::keyClick(buttons[2], Qt::Key_Down); // already last: stays
        QCOMPARE(bar.currentIndex(), 2);
        QCOMPARE(changed.count(), 2);
        QTest::keyClick(buttons[2], Qt::Key_Home);
        QCOMPARE(bar.currentIndex(), 0);
        QTest::keyClick(buttons[0], Qt::Key_Up);
        QCOMPARE(bar.currentIndex(), 0);
    }

    // ---- theme ---------------------------------------------------------------------------

    void themeDoesNothingWhenTheModeDoesNotChange() {
        Theme theme(*qApp);
        QSignalSpy changed(&theme, &Theme::changed);
        theme.setMode(ThemeMode::Dark);
        QCOMPARE(changed.count(), 1);
        theme.setMode(ThemeMode::Dark);
        QCOMPARE(changed.count(), 1);
        theme.setMode(ThemeMode::Light);
        QCOMPARE(changed.count(), 2);
        QVERIFY(!theme.isDark());
        QVERIFY(qApp->styleSheet().contains("QPushButton"));
    }

    // ---- main window ---------------------------------------------------------------------

    void narrowWindowUsesTheCompactSidebar() {
        Fixture f;
        f.window.resize(1200, 760);
        f.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        QTRY_VERIFY(!f.window.sidebar()->isCompact());
        f.window.resize(MainWindow::kCompactBelow - 100, 600);
        QTRY_VERIFY(f.window.sidebar()->isCompact());
        f.window.resize(1200, 760);
        QTRY_VERIFY(!f.window.sidebar()->isCompact());
        QVERIFY(f.window.minimumWidth() <= 720);
    }

    void dashboardUsesOneColumnWhenNarrow() {
        Fixture f;
        f.window.resize(1300, 800);
        f.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        auto* dashboard = qobject_cast<DashboardPage*>(f.window.pages()->widget(MainWindow::PageDashboard));
        QVERIFY(dashboard);
        QTRY_COMPARE(dashboard->columns(), 2);
        f.window.resize(760, 700);
        QTRY_COMPARE(dashboard->columns(), 1);
        f.window.resize(1300, 800);
        QTRY_COMPARE(dashboard->columns(), 2);
    }

    void keyboardCyclesThroughThePages() {
        Fixture f;
        f.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        f.window.showPage(MainWindow::PageDashboard);
        QTest::keyClick(&f.window, Qt::Key_PageDown, Qt::ControlModifier);
        QCOMPARE(f.window.currentPage(), int(MainWindow::PageScreen));
        QTest::keyClick(&f.window, Qt::Key_PageUp, Qt::ControlModifier);
        QCOMPARE(f.window.currentPage(), int(MainWindow::PageDashboard));
        QTest::keyClick(&f.window, Qt::Key_PageUp, Qt::ControlModifier); // wraps to the last
        QCOMPARE(f.window.currentPage(), int(MainWindow::PageLogs));
        QTest::keyClick(&f.window, Qt::Key_PageDown, Qt::ControlModifier); // and back to the first
        QCOMPARE(f.window.currentPage(), int(MainWindow::PageDashboard));
    }

    void aProblemStaysVisibleOnEveryPageUntilDismissed() {
        Fixture f;
        f.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        f.window.showPage(MainWindow::PageDashboard);
        QVERIFY(!f.window.banner()->isActive());

        Guidance g{"scrcpy crashed.", "It stopped with signal 11.", "Start mirroring again."};
        f.window.reportProblem("screen", g, MainWindow::PageScreen);
        QVERIFY(f.window.banner()->isActive());
        QVERIFY(f.window.banner()->isVisible());
        QCOMPARE(f.window.banner()->title(), QString("scrcpy crashed."));
        QVERIFY(f.window.banner()->detail().contains("signal 11"));
        QVERIFY(f.window.banner()->detail().contains("Start mirroring again."));

        f.window.showPage(MainWindow::PageLogs);
        QVERIFY(f.window.banner()->isVisible()); // still there on another page

        // "Show details" takes the user to the page that has them.
        QTest::mouseClick(f.window.banner()->findChild<QPushButton*>("ProblemAction"), Qt::LeftButton);
        QCOMPARE(f.window.currentPage(), int(MainWindow::PageScreen));

        QTest::mouseClick(f.window.banner()->findChild<QPushButton*>("ProblemClose"), Qt::LeftButton);
        QVERIFY(!f.window.banner()->isVisible());
        QVERIFY(f.window.banner()->parentWidget()->isHidden());
    }

    void anEmptyProblemIsIgnored() {
        Fixture f;
        f.window.reportProblem("screen", Guidance{}, MainWindow::PageScreen);
        QVERIFY(!f.window.banner()->isActive());
    }

    void aCrashOfTheLastRunIsReported() {
        Fixture f;
        f.window.show();
        f.window.reportCrash(f.tmp.path() + "/logs/crash-123.txt");
        QVERIFY(f.window.banner()->isActive());
        QVERIFY(f.window.banner()->title().contains("closed unexpectedly"));
        QVERIFY(f.window.banner()->detail().contains("crash-123.txt"));
        QCOMPARE(f.window.banner()->property("kind").toString(), QString("warning"));
    }

    void theReportIsCopiedWithoutPersonalDetails() {
        Fixture f;
        f.window.show();
        logInfo("test", "a line for the report");
        const QString report = f.window.diagnosticReport();
        QVERIFY(report.startsWith("Scrism diagnostic report"));
        QVERIFY(report.contains("[System]"));
        QVERIFY(report.contains("Screen mirroring: Stopped"));
        QVERIFY(report.contains("Selected phone: none"));
        QVERIFY(report.contains("a line for the report"));
        QVERIFY(!report.contains(QDir::homePath() + "/"));

        QApplication::clipboard()->clear();
        f.window.copyReport();
        QVERIFY(QApplication::clipboard()->text().startsWith("Scrism diagnostic report"));
        QVERIFY(f.window.statusBar()->currentMessage().contains("copied"));
    }

    void theBannerCopyButtonCopiesTheReport() {
        Fixture f;
        f.window.show();
        f.window.reportProblem("camera", Guidance{"Camera busy.", "x", "y"}, MainWindow::PageCamera);
        QApplication::clipboard()->clear();
        QTest::mouseClick(f.window.banner()->findChild<QPushButton*>("ProblemCopy"), Qt::LeftButton);
        QVERIFY(QApplication::clipboard()->text().contains("[Recent log]"));
    }

    void statusBarShowsTheThreeSessionsAndThePhoneLast() {
        Fixture f;
        f.window.show();
        QVERIFY(f.window.sessionStrip());
        for (int i = 0; i < SessionStrip::SessionCount; ++i) {
            QCOMPARE(f.window.sessionStrip()->kind(SessionStrip::Session(i)), StatusDot::Kind::Idle);
        }
        // No session is running: none of the session items shows a dot.
        QCOMPARE(f.window.sidebar()->indicator(MainWindow::PageScreen), StatusDot::Kind::None);
        QCOMPARE(f.window.sidebar()->indicator(MainWindow::PageCamera), StatusDot::Kind::None);
        QCOMPARE(f.window.sidebar()->indicator(MainWindow::PageWebcam), StatusDot::Kind::None);
        // The phone label is still the last label of the status bar, and it is really shown.
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        QLabel* phone = f.window.statusBar()->findChildren<QLabel*>().last();
        QCOMPARE(phone->text(), QString("No device selected"));
        QTRY_VERIFY(phone->width() > 60);
    }

    void aHiddenLogPageCatchesUpWhenItIsShown() {
        Fixture f;
        f.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        f.window.showPage(MainWindow::PageDashboard);
        auto* page = qobject_cast<LogPage*>(f.window.pages()->widget(MainWindow::PageLogs));
        auto* view = page->findChild<QPlainTextEdit*>("LogView");
        QVERIFY(page && view);

        logInfo("test", "written while the page was hidden");
        QVERIFY(page->isStale());
        QVERIFY(!view->toPlainText().contains("written while the page was hidden"));

        f.window.showPage(MainWindow::PageLogs);
        QVERIFY(!page->isStale());
        QVERIFY(view->toPlainText().contains("written while the page was hidden"));

        logInfo("test", "written while it is shown");
        QVERIFY(view->toPlainText().contains("written while it is shown"));
    }

    void theLogPageHasACopyReportButton() {
        Fixture f;
        f.window.show();
        f.window.showPage(MainWindow::PageLogs);
        QPushButton* button = nullptr;
        for (auto* b : f.window.pages()->widget(MainWindow::PageLogs)->findChildren<QPushButton*>()) {
            if (b->text() == "Copy report") {
                button = b;
            }
        }
        QVERIFY(button);
        QApplication::clipboard()->clear();
        QTest::mouseClick(button, Qt::LeftButton);
        QVERIFY(QApplication::clipboard()->text().startsWith("Scrism diagnostic report"));
    }

    void aHiddenDashboardCatchesUpWhenItIsShown() {
        Fixture f;
        f.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        auto* dashboard = f.window.pages()->widget(MainWindow::PageDashboard);
        auto badges = dashboard->findChildren<StatusBadge*>();
        QVERIFY(!badges.isEmpty());
        f.window.showPage(MainWindow::PageLogs);
        QVERIFY(dashboard->isHidden());
        // The Dashboard is not redrawn while hidden, and is complete when it is shown again.
        f.window.showPage(MainWindow::PageDashboard);
        QVERIFY(!dashboard->isHidden());
        bool hasStopped = false;
        for (auto* b : badges) {
            hasStopped = hasStopped || b->text() == "Stopped";
        }
        QVERIFY(hasStopped);
    }

    void theDashboardShowsMemoryUse() {
        Fixture f;
        f.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.window));
        f.window.showPage(MainWindow::PageDashboard);
        QString all;
        for (auto* l : f.window.pages()->widget(MainWindow::PageDashboard)->findChildren<QLabel*>()) {
            all += l->text() + "\n";
        }
        QVERIFY2(all.contains("Scrism ") && all.contains(" MB"), qPrintable(all));
        QVERIFY(all.contains("CPU time") || all.contains("since the last check"));
    }
};

QTEST_MAIN(TestPolish)
#include "tst_polish.moc"
