#pragma once

#include "SectionPage.h"
#include "core/AppPaths.h"
#include "core/Settings.h"
#include "scrcpy/ScreenSession.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace scrism {

class Card;
class DeviceManager;
class ScreenshotService;
class ScrcpyEnvironment;
class SettingsStore;
class StatusBadge;

// Screen mirroring: video and window options, Start / Stop / Restart and
// Screenshot. The live picture is scrcpy's own window; this page controls it and
// reports what happens.
class ScreenPage : public SectionPage {
    Q_OBJECT
public:
    ScreenPage(ScreenSession& session, ScreenshotService& screenshots,
               ScrcpyEnvironment& environment, DeviceManager& devices, SettingsStore& store,
               const AppPaths& paths, QWidget* parent = nullptr);

    // The options as currently shown on the page.
    ScreenOptions currentOptions() const;

private slots:
    void start();
    void restart();
    void takeScreenshot();
    void onScreenshotFinished(const QString& path, const scrism::Guidance& error);
    void updateUi();

private:
    void applyDefaults(const AppSettings& settings);
    void refreshNotice();
    void refreshDetails();

    ScreenSession& m_session;
    ScreenshotService& m_shots;
    ScrcpyEnvironment& m_env;
    DeviceManager& m_devices;
    SettingsStore& m_store;
    QString m_screenshotDir;
    Guidance m_refusal; // why the last Start click was refused

    QLabel* m_deviceLabel;
    StatusBadge* m_scrcpyBadge;
    StatusBadge* m_sessionBadge;

    QComboBox* m_resolution;
    QComboBox* m_fps;
    QComboBox* m_bitrate;
    QComboBox* m_rotation;
    QCheckBox* m_fullscreen;
    QCheckBox* m_onTop;
    QCheckBox* m_borderless;
    QCheckBox* m_control;

    QPushButton* m_startButton;
    QPushButton* m_stopButton;
    QPushButton* m_restartButton;
    QPushButton* m_shotButton;
    QLabel* m_hint;
    QLabel* m_shotLabel;

    Card* m_detailsCard;
    QPlainTextEdit* m_details;
};

} // namespace scrism
