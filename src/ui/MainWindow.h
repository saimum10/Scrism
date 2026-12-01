#pragma once

#include "adb/DeviceInfo.h"
#include "core/AppPaths.h"
#include "core/Diagnostics.h"

#include <QMainWindow>

#include "widgets/StatusDot.h"

#include <functional>

class QLabel;
class QStackedWidget;
class QResizeEvent;

namespace scrism {

class ElidedLabel;
class LogPage;
class ProblemBanner;
class SessionStrip;
class CameraLister;
class CameraSession;
class ConnectionService;
class DeviceManager;
class Logger;
class ScreenSession;
class ScreenshotService;
class ScrcpyEnvironment;
class SettingsPage;
class SettingsStore;
class Sidebar;
class Theme;
class V4l2ModuleLoader;
class V4l2Monitor;
class WebcamSession;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Page {
        PageDashboard,
        PageScreen,
        PageCamera,
        PageWebcam,
        PageConnection,
        PageSettings,
        PageLogs,
        PageCount
    };

    MainWindow(const AppPaths& paths, SettingsStore& store, Logger& logger, Theme& theme,
               DeviceManager& devices, QWidget* parent = nullptr);

    int currentPage() const;
    void showPage(int page);
    Sidebar* sidebar() const { return m_sidebar; }
    QStackedWidget* pages() const { return m_stack; }
    ScreenSession* screenSession() const { return m_screen; }
    CameraSession* cameraSession() const { return m_camera; }
    CameraLister* cameraLister() const { return m_cameraLister; }
    WebcamSession* webcamSession() const { return m_webcam; }
    V4l2Monitor* v4l2Monitor() const { return m_v4l2; }
    V4l2ModuleLoader* v4l2Loader() const { return m_v4l2Loader; }
    ConnectionService* connectionService() const { return m_connection; }
    ScrcpyEnvironment* scrcpy() const { return m_scrcpy; }
    ProblemBanner* banner() const { return m_banner; }
    SessionStrip* sessionStrip() const { return m_strip; }

    // The sidebar shows only icons when the window is narrower than this.
    static constexpr int kCompactBelow = 980;

    // Shows a problem above the pages until it is dismissed. source names where it comes
    // from ("screen", "camera", "webcam", "adb"); page is the page that has the details
    // (-1 for none).
    void reportProblem(const QString& source, const Guidance& guidance, int page = -1);
    // Tells the user that the last run ended in a crash and where the report is.
    void reportCrash(const QString& reportPath);
    // Version, system, state of every part and the latest log lines, as text.
    QString diagnosticReport() const;
    void copyReport();

protected:
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void applySettings();
    void updateDeviceLabel();
    void updateIndicators();
    void updateAdbProblem();
    void nextPage(int step);

    SettingsStore& m_store;
    DeviceManager& m_devices;
    Logger& m_logger;
    Theme& m_theme;
    Sidebar* m_sidebar;
    QStackedWidget* m_stack;
    ElidedLabel* m_deviceLabel;
    StatusDot* m_deviceDot;
    SessionStrip* m_strip;
    ProblemBanner* m_banner;
    LogPage* m_logPage;
    QString m_bannerSource;
    std::function<void()> m_bannerAction;
    ScrcpyEnvironment* m_scrcpy;
    ScreenSession* m_screen;
    CameraSession* m_camera;
    CameraLister* m_cameraLister;
    V4l2Monitor* m_v4l2;
    V4l2ModuleLoader* m_v4l2Loader;
    WebcamSession* m_webcam;
    ConnectionService* m_connection;
    ScreenshotService* m_shots;
    QString m_scrcpyPath; // the setting the environment was last configured with
};

} // namespace scrism
