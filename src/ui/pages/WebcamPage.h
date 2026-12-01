#pragma once

#include "SectionPage.h"
#include "core/Settings.h"
#include "scrcpy/CameraSession.h"
#include "scrcpy/WebcamSession.h"
#include "v4l2/V4l2ModuleLoader.h"

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace scrism {

class Card;
class CameraLister;
class DeviceManager;
class NoticeBox;
class ScrcpyEnvironment;
class SettingsStore;
class StatusBadge;
class V4l2Monitor;
struct CameraInfo;

// Virtual webcam: the phone camera as a webcam (/dev/videoN) for other programs. The page
// shows whether the v4l2loopback module is there, helps to install or load it, lets the
// user choose the virtual camera, the phone camera, size and frame rate, and starts and
// stops the stream. Without the module everything else in Scrism keeps working.
class WebcamPage : public SectionPage {
    Q_OBJECT
public:
    WebcamPage(WebcamSession& session, CameraSession& camera, CameraLister& lister,
               V4l2Monitor& monitor, V4l2ModuleLoader& loader, ScrcpyEnvironment& environment,
               DeviceManager& devices, SettingsStore& store, QWidget* parent = nullptr);

    // The options as currently shown on the page.
    WebcamOptions currentOptions() const;

    // Loading the module asks the user first. The question is a message box; tests replace
    // it. The handler gets the command that will run and returns true to go on.
    void setConfirmHandler(std::function<bool(const QString& command)> handler);

protected:
    void showEvent(QShowEvent* event) override;

private slots:
    void start();
    void restart();
    void detect();
    void loadModule();
    void copyCommand();
    void onModuleLoaded(const scrism::V4l2ModuleLoader::Result& result);
    void onFacingChanged();
    void onLensChanged();
    void onListerChanged();
    void onMonitorChanged();
    void updateUi();

private:
    void applyDefaults(const AppSettings& settings);
    void rebuildVideoDevices();
    void rebuildFacing();
    void rebuildLens();
    void rebuildChoices();
    const CameraInfo* chosenCamera() const;
    bool listIsCurrent() const;
    void refreshModule();
    void refreshNotice();
    void refreshDetails();

    WebcamSession& m_session;
    CameraSession& m_camera;
    CameraLister& m_lister;
    V4l2Monitor& m_monitor;
    V4l2ModuleLoader& m_loader;
    ScrcpyEnvironment& m_env;
    DeviceManager& m_devices;
    SettingsStore& m_store;
    AppSettings m_applied;
    bool m_defaultsDone = false;
    Guidance m_refusal; // why the last Start click was refused
    std::function<bool(const QString&)> m_confirm;
    QString m_loadMessage; // result of the last "Load module"
    int m_loadKind = 0;    // NoticeBox::Kind of m_loadMessage

    QLabel* m_deviceLabel;
    StatusBadge* m_scrcpyBadge;
    StatusBadge* m_androidBadge;
    StatusBadge* m_moduleBadge;
    StatusBadge* m_sessionBadge;
    QLabel* m_outputLabel;

    QComboBox* m_video;
    QPushButton* m_refreshButton;
    NoticeBox* m_moduleBox;
    QLabel* m_commandTitle;
    QLineEdit* m_command;
    QPushButton* m_copyButton;
    QPushButton* m_loadButton;
    QLabel* m_adviceNote;

    QComboBox* m_facing;
    QComboBox* m_lens;
    QComboBox* m_size;
    QComboBox* m_fps;
    QComboBox* m_bitrate;
    QComboBox* m_orientation;
    QCheckBox* m_preview;
    QPushButton* m_detectButton;

    QPushButton* m_startButton;
    QPushButton* m_stopButton;
    QPushButton* m_restartButton;
    QLabel* m_hint;

    Card* m_detailsCard;
    QPlainTextEdit* m_details;
};

} // namespace scrism
