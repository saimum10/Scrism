#include "MainWindow.h"

#include "Icons.h"
#include "Sidebar.h"
#include "Theme.h"
#include "adb/ConnectionService.h"
#include "adb/DeviceManager.h"
#include "core/AppInfo.h"
#include "core/DiagnosticReport.h"
#include "core/Logger.h"
#include "core/SettingsStore.h"
#include "pages/CameraPage.h"
#include "pages/ConnectionPage.h"
#include "pages/DashboardPage.h"
#include "pages/LogPage.h"
#include "pages/ScreenPage.h"
#include "pages/SettingsPage.h"
#include "pages/WebcamPage.h"
#include "scrcpy/CameraLister.h"
#include "scrcpy/CameraSession.h"
#include "scrcpy/ScreenSession.h"
#include "scrcpy/ScreenshotService.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "scrcpy/WebcamSession.h"
#include "ui/widgets/ElidedLabel.h"
#include "ui/widgets/ProblemBanner.h"
#include "ui/widgets/SessionStrip.h"
#include "v4l2/V4l2ModuleLoader.h"
#include "v4l2/V4l2Monitor.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <type_traits>
#include <QVBoxLayout>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>

namespace scrism {

namespace {

// Dot of a mirroring session: grey while idle, green when running, amber while starting
// or stopping, red after a failure.
template <class Session>
StatusDot::Kind dotFor(const Session& session) {
    using State = typename Session::State;
    switch (session.state()) {
        case State::Starting:
        case State::Stopping:
            return StatusDot::Kind::Busy;
        case State::Running:
            return StatusDot::Kind::Ok;
        case State::Idle:
            break;
    }
    return session.lastEnd().isProblem() ? StatusDot::Kind::Error : StatusDot::Kind::Idle;
}

template <class Session>
QString textFor(const Session& session) {
    using State = typename Session::State;
    switch (session.state()) {
        case State::Starting:
            return QObject::tr("Starting");
        case State::Running:
            return QObject::tr("Running");
        case State::Stopping:
            return QObject::tr("Stopping");
        case State::Idle:
            break;
    }
    return session.lastEnd().isProblem() ? QObject::tr("Failed") : QObject::tr("Stopped");
}

StatusDot::Kind dotForDevice(const DeviceManager& devices) {
    if (!devices.hasSelection()) {
        return StatusDot::Kind::Idle;
    }
    switch (devices.selectedDevice().state) {
        case DeviceState::Online:
            return StatusDot::Kind::Ok;
        case DeviceState::Offline:
        case DeviceState::Disconnected:
            return StatusDot::Kind::Error;
        default:
            return StatusDot::Kind::Busy;
    }
}

} // namespace

MainWindow::MainWindow(const AppPaths& paths, SettingsStore& store, Logger& logger, Theme& theme,
                       DeviceManager& devices, QWidget* parent)
    : QMainWindow(parent), m_store(store), m_devices(devices), m_logger(logger), m_theme(theme) {
    setWindowTitle(tr("Scrism"));
    setWindowIcon(icons::appIcon());
    setMinimumSize(720, 520);
    resize(1100, 720);

    const QList<Sidebar::Item> items = {
        {tr("Dashboard"), "dashboard"},
        {tr("Screen"), "screen"},
        {tr("Camera"), "camera"},
        {tr("Virtual Webcam"), "webcam"},
        {tr("Connection"), "connection"},
        {tr("Settings"), "settings"},
        {tr("Logs"), "logs"},
    };
    m_sidebar = new Sidebar(items, QString::fromLatin1(kAppVersion), m_theme, this);

    // scrcpy: found and checked in the background right after the window is up.
    m_scrcpy = new ScrcpyEnvironment(m_devices.client(), this);
    m_screen = new ScreenSession(*m_scrcpy, m_devices, this);
    m_camera = new CameraSession(*m_scrcpy, m_devices, this);
    m_cameraLister = new CameraLister(*m_scrcpy, m_devices, this);
    m_v4l2 = new V4l2Monitor(this);
    m_v4l2Loader = new V4l2ModuleLoader(this);
    m_webcam = new WebcamSession(*m_scrcpy, m_devices, *m_v4l2, this);
    m_shots = new ScreenshotService(m_devices.client(), this);
    m_connection = new ConnectionService(m_devices, m_store, this);
    m_scrcpyPath = m_store.settings().scrcpyPath;

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(
        new DashboardPage(paths, readSystemInfo(), m_devices, *m_scrcpy, *m_screen, *m_camera,
                          *m_webcam, *m_v4l2));
    m_stack->addWidget(new ScreenPage(*m_screen, *m_shots, *m_scrcpy, m_devices, m_store, paths));
    m_stack->addWidget(
        new CameraPage(*m_camera, *m_cameraLister, *m_scrcpy, m_devices, m_store));
    m_stack->addWidget(new WebcamPage(*m_webcam, *m_camera, *m_cameraLister, *m_v4l2,
                                      *m_v4l2Loader, *m_scrcpy, m_devices, m_store));
    m_stack->addWidget(new ConnectionPage(m_devices, *m_connection, m_store));
    auto* settingsPage = new SettingsPage(m_store, paths);
    m_stack->addWidget(settingsPage);
    m_logPage = new LogPage(m_logger, m_theme);
    m_stack->addWidget(m_logPage);
    Q_ASSERT(m_stack->count() == PageCount);

    // The banner for problems sits above the pages, so a failure is seen on every page.
    m_banner = new ProblemBanner(this);
    auto* right = new QWidget(this);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    auto* bannerHolder = new QWidget(right);
    auto* bannerLayout = new QVBoxLayout(bannerHolder);
    bannerLayout->setContentsMargins(28, 14, 28, 0);
    bannerLayout->addWidget(m_banner);
    bannerHolder->setVisible(false);
    rightLayout->addWidget(bannerHolder);
    rightLayout->addWidget(m_stack, 1);
    connect(m_banner, &ProblemBanner::dismissed, this, [this, bannerHolder] {
        bannerHolder->hide();
        m_bannerSource.clear();
        m_bannerAction = nullptr;
    });

    auto* central = new QWidget(this);
    auto* layout = new QHBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_sidebar);
    layout->addWidget(right, 1);
    setCentralWidget(central);

    // Status bar: message on the left, then the three sessions, then the selected phone.
    // (Created in this order: the phone label is the last label of the status bar.)
    m_strip = new SessionStrip(this);
    statusBar()->addPermanentWidget(m_strip);
    m_deviceDot = new StatusDot(this);
    statusBar()->addPermanentWidget(m_deviceDot);
    m_deviceLabel = new ElidedLabel(this);
    m_deviceLabel->setObjectName(QStringLiteral("Muted"));
    m_deviceLabel->setMaximumWidth(360);
    statusBar()->addPermanentWidget(m_deviceLabel);
    updateDeviceLabel();
    updateIndicators();
    statusBar()->setSizeGripEnabled(false);

    // Ctrl+1 ... Ctrl+7 switch pages.
    for (int i = 0; i < PageCount; ++i) {
        auto* action = new QAction(this);
        action->setShortcut(QKeySequence(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_1 + i)));
        connect(action, &QAction::triggered, this, [this, i] { showPage(i); });
        addAction(action);
    }

    // Ctrl+Tab / Ctrl+Shift+Tab (also Ctrl+PageDown / Ctrl+PageUp) go to the next or previous
    // page, F5 refreshes the device list.
    const QList<std::pair<QKeySequence, int>> cycle = {
        {QKeySequence(Qt::CTRL | Qt::Key_Tab), 1},
        {QKeySequence(Qt::CTRL | Qt::Key_PageDown), 1},
        {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab), -1},
        {QKeySequence(Qt::CTRL | Qt::Key_PageUp), -1},
    };
    for (const auto& [keys, step] : cycle) {
        auto* action = new QAction(this);
        action->setShortcut(keys);
        connect(action, &QAction::triggered, this, [this, step = step] { nextPage(step); });
        addAction(action);
    }
    auto* refreshAction = new QAction(this);
    refreshAction->setShortcut(QKeySequence(Qt::Key_F5));
    connect(refreshAction, &QAction::triggered, &m_devices, &DeviceManager::refresh);
    addAction(refreshAction);

    connect(m_sidebar, &Sidebar::currentChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(m_logPage, &LogPage::reportRequested, this, &MainWindow::copyReport);
    connect(m_banner, &ProblemBanner::copyReportRequested, this, &MainWindow::copyReport);
    connect(m_banner, &ProblemBanner::actionRequested, this, [this] {
        if (m_bannerAction) {
            m_bannerAction();
        }
    });
    connect(&m_store, &SettingsStore::changed, this, &MainWindow::applySettings);
    connect(m_screen, &ScreenSession::ended, this, [this](const ScreenSession::Ended& end) {
        switch (end.kind) {
            case ScreenSession::End::DeviceLost:
            case ScreenSession::End::Failed:
                statusBar()->showMessage(end.guidance.what, 8000);
                reportProblem(QStringLiteral("screen"), end.guidance, PageScreen);
                break;
            case ScreenSession::End::Closed:
                statusBar()->showMessage(tr("The mirroring window was closed"), 5000);
                break;
            case ScreenSession::End::Stopped:
                statusBar()->showMessage(tr("Screen mirroring stopped"), 4000);
                break;
            case ScreenSession::End::None:
                break;
        }
    });
    connect(m_camera, &CameraSession::ended, this, [this](const CameraSession::Ended& end) {
        switch (end.kind) {
            case CameraSession::End::DeviceLost:
            case CameraSession::End::Failed:
                statusBar()->showMessage(end.guidance.what, 8000);
                reportProblem(QStringLiteral("camera"), end.guidance, PageCamera);
                break;
            case CameraSession::End::Closed:
                statusBar()->showMessage(tr("The camera window was closed"), 5000);
                break;
            case CameraSession::End::Stopped:
                statusBar()->showMessage(tr("Camera mirroring stopped"), 4000);
                break;
            case CameraSession::End::None:
                break;
        }
    });
    connect(m_webcam, &WebcamSession::ended, this, [this](const WebcamSession::Ended& end) {
        switch (end.kind) {
            case WebcamSession::End::DeviceLost:
            case WebcamSession::End::Failed:
                statusBar()->showMessage(end.guidance.what, 8000);
                reportProblem(QStringLiteral("webcam"), end.guidance, PageWebcam);
                break;
            case WebcamSession::End::Closed:
                statusBar()->showMessage(tr("The virtual webcam ended"), 5000);
                break;
            case WebcamSession::End::Stopped:
                statusBar()->showMessage(tr("Virtual webcam stopped"), 4000);
                break;
            case WebcamSession::End::None:
                break;
        }
    });
    // A new start of a session clears the problem that this session reported before.
    auto clearOnStart = [this](const QString& source, auto* session) {
        connect(session, &std::remove_pointer_t<decltype(session)>::stateChanged, this,
                [this, source, session] {
                    updateIndicators();
                    if (m_bannerSource == source && session->active()) {
                        m_banner->dismiss();
                    }
                });
    };
    clearOnStart(QStringLiteral("screen"), m_screen);
    clearOnStart(QStringLiteral("camera"), m_camera);
    clearOnStart(QStringLiteral("webcam"), m_webcam);
    connect(&m_devices, &DeviceManager::serverStateChanged, this, &MainWindow::updateAdbProblem);
    connect(&m_devices, &DeviceManager::selectionChanged, this, &MainWindow::updateDeviceLabel);
    connect(&m_devices, &DeviceManager::devicesChanged, this, &MainWindow::updateDeviceLabel);
    connect(m_connection, &ConnectionService::finished, this,
            [this](const ConnectionService::Outcome& outcome) {
                statusBar()->showMessage(outcome.message, outcome.ok ? 5000 : 8000);
            });
    connect(&m_devices, &DeviceManager::operationFinished, this,
            [this](DeviceManager::Operation, const QString&, bool, const QString& message) {
                statusBar()->showMessage(message, 6000);
            });
    connect(settingsPage, &SettingsPage::saved, this,
            [this] { statusBar()->showMessage(tr("Settings saved"), 3000); });

    const QByteArray geometry = m_store.windowGeometry();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
    int page = m_store.lastPage();
    if (page < 0 || page >= PageCount) {
        page = PageDashboard;
    }
    showPage(page);

    // Which video devices there are is read once at start-up (the Dashboard shows it) and
    // again whenever the Virtual Webcam page is shown; nothing polls.
    QTimer::singleShot(0, m_v4l2, &V4l2Monitor::refresh);
    QTimer::singleShot(0, m_scrcpy, [this] {
        m_scrcpy->configure(QCoreApplication::applicationDirPath(), m_scrcpyPath);
    });
}

int MainWindow::currentPage() const {
    return m_stack->currentIndex();
}

void MainWindow::showPage(int page) {
    if (page < 0 || page >= m_stack->count()) {
        return;
    }
    m_sidebar->setCurrentIndex(page);
    m_stack->setCurrentIndex(page);
}

void MainWindow::updateDeviceLabel() {
    m_deviceDot->setKind(dotForDevice(m_devices));
    if (!m_devices.hasSelection()) {
        m_deviceLabel->setText(tr("No device selected"));
        m_sidebar->setIndicator(PageConnection, StatusDot::Kind::None);
        return;
    }
    const AdbDevice d = m_devices.selectedDevice();
    m_deviceLabel->setText(QStringLiteral("%1  \u00b7  %2").arg(d.fullName(), stateText(d.state)));
    const StatusDot::Kind kind = dotForDevice(m_devices);
    // The connection item only shows a dot when the phone needs attention.
    m_sidebar->setIndicator(PageConnection,
                            kind == StatusDot::Kind::Ok ? StatusDot::Kind::None : kind,
                            stateText(d.state));
}

void MainWindow::updateIndicators() {
    struct Row {
        SessionStrip::Session strip;
        int page;
        StatusDot::Kind kind;
        QString text;
    };
    const Row rows[] = {
        {SessionStrip::Screen, PageScreen, dotFor(*m_screen), textFor(*m_screen)},
        {SessionStrip::Camera, PageCamera, dotFor(*m_camera), textFor(*m_camera)},
        {SessionStrip::Webcam, PageWebcam, dotFor(*m_webcam), textFor(*m_webcam)},
    };
    for (const Row& row : rows) {
        m_strip->setKind(row.strip, row.kind, row.text);
        m_sidebar->setIndicator(row.page,
                                row.kind == StatusDot::Kind::Idle ? StatusDot::Kind::None
                                                                  : row.kind,
                                row.text);
    }
}

// adb is the foundation of everything else, so when it cannot run the user is told on every
// page, not only on the Dashboard.
void MainWindow::updateAdbProblem() {
    const DeviceManager::ServerState state = m_devices.serverState();
    if (state == DeviceManager::ServerState::Failed) {
        reportProblem(QStringLiteral("adb"), m_devices.serverGuidance(), PageDashboard);
    } else if (state == DeviceManager::ServerState::Running && m_bannerSource == QLatin1String("adb")) {
        m_banner->dismiss();
    }
}

void MainWindow::reportProblem(const QString& source, const Guidance& guidance, int page) {
    if (guidance.isEmpty()) {
        return;
    }
    QStringList detail;
    if (!guidance.cause.isEmpty()) {
        detail << guidance.cause;
    }
    if (!guidance.action.isEmpty()) {
        detail << guidance.action;
    }
    QString actionText;
    m_bannerAction = nullptr;
    if (page >= 0 && page < PageCount) {
        actionText = tr("Show details");
        m_bannerAction = [this, page] { showPage(page); };
    }
    m_bannerSource = source;
    m_banner->parentWidget()->show();
    m_banner->showProblem(guidance.what, detail.join(QLatin1Char('\n')),
                          ProblemBanner::Kind::Error, actionText);
}

void MainWindow::reportCrash(const QString& reportPath) {
    const QString folder = QFileInfo(reportPath).absolutePath();
    m_bannerSource = QStringLiteral("crash");
    m_bannerAction = [folder] { QDesktopServices::openUrl(QUrl::fromLocalFile(folder)); };
    m_banner->parentWidget()->show();
    m_banner->showProblem(
        tr("Scrism closed unexpectedly the last time it ran."),
        tr("A crash report was saved as %1. Copy the report below and attach it, together with "
           "the log, when you report the problem.")
            .arg(QDir::toNativeSeparators(reportPath)),
        ProblemBanner::Kind::Warning, tr("Show report folder"));
}

QString MainWindow::diagnosticReport() const {
    ReportInput in;
    in.system = readSystemInfo();
    in.homeDir = QDir::homePath();
    in.log = m_logger.recent();
    in.generated = QDateTime::currentDateTime();
    in.status << qMakePair(tr("Screen mirroring"), textFor(*m_screen))
              << qMakePair(tr("Camera mirroring"), textFor(*m_camera))
              << qMakePair(tr("Virtual webcam"), textFor(*m_webcam));
    if (m_devices.hasSelection()) {
        const AdbDevice d = m_devices.selectedDevice();
        in.status << qMakePair(tr("Selected phone"), d.fullName())
                  << qMakePair(tr("Android"), d.androidRelease.isEmpty() ? QStringLiteral("n/a")
                                                                        : d.androidRelease)
                  << qMakePair(tr("Connection"), transportText(d.transport()))
                  << qMakePair(tr("Phone state"), stateText(d.state));
    } else {
        in.status << qMakePair(tr("Selected phone"), tr("none"));
    }
    for (const AdbDevice& d : m_devices.devices()) {
        in.serials << d.serial;
    }
    in.status << qMakePair(tr("adb"), m_devices.adbVersion().isEmpty() ? tr("not running")
                                                                       : m_devices.adbVersion())
              << qMakePair(tr("adb program"), m_devices.client().config().adbPath);
    switch (m_scrcpy->state()) {
        case ScrcpyEnvironment::State::Ready:
            in.status << qMakePair(tr("scrcpy"), m_scrcpy->capabilities().version)
                      << qMakePair(tr("scrcpy program"), m_scrcpy->path());
            break;
        case ScrcpyEnvironment::State::NotFound:
            in.status << qMakePair(tr("scrcpy"), tr("not found"));
            break;
        case ScrcpyEnvironment::State::Failed:
            in.status << qMakePair(tr("scrcpy"), tr("not usable: %1").arg(m_scrcpy->problem().what));
            break;
        default:
            in.status << qMakePair(tr("scrcpy"), tr("being checked"));
            break;
    }
    in.status << qMakePair(tr("Data folder"), m_store.filePath());
    return buildDiagnosticReport(in);
}

void MainWindow::copyReport() {
    QApplication::clipboard()->setText(diagnosticReport());
    statusBar()->showMessage(tr("Report copied to the clipboard"), 4000);
}

void MainWindow::nextPage(int step) {
    showPage((currentPage() + step + PageCount) % PageCount);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    m_sidebar->setCompact(width() < kCompactBelow);
}

void MainWindow::applySettings() {
    const AppSettings& s = m_store.settings();
    m_theme.setMode(s.theme);
    m_logger.setLevel(s.logLevel);
    m_logger.setKeepFiles(s.logKeepFiles);
    if (s.scrcpyPath != m_scrcpyPath) {
        m_scrcpyPath = s.scrcpyPath;
        m_scrcpy->configure(QCoreApplication::applicationDirPath(), m_scrcpyPath);
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // scrcpy must not outlive Scrism.
    m_screen->shutdown();
    m_camera->shutdown();
    m_webcam->shutdown();
    m_store.saveWindowState(saveGeometry(), currentPage());
    logInfo("app", tr("Main window closed"));
    QMainWindow::closeEvent(event);
}

} // namespace scrism
