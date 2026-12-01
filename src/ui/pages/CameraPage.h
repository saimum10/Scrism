#pragma once

#include "SectionPage.h"
#include "core/Settings.h"
#include "scrcpy/CameraSession.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace scrism {

class Card;
class CameraLister;
class DeviceManager;
class ScrcpyEnvironment;
class SettingsStore;
class StatusBadge;
struct CameraInfo;

// Camera mirroring: front or back camera, size, frame rate, bitrate and
// orientation, Start / Stop / Restart. The live picture is scrcpy's own window;
// this page controls it and reports what happens. It works without asking the
// phone anything; "Detect cameras" adds the sizes and frame rates the phone offers.
class CameraPage : public SectionPage {
    Q_OBJECT
public:
    CameraPage(CameraSession& session, CameraLister& lister, ScrcpyEnvironment& environment,
               DeviceManager& devices, SettingsStore& store, QWidget* parent = nullptr);

    // The options as currently shown on the page.
    CameraOptions currentOptions() const;

private slots:
    void start();
    void restart();
    void detect();
    void onFacingChanged();
    void onLensChanged();
    void onListerChanged();
    void updateUi();

private:
    void applyDefaults(const AppSettings& settings);
    void rebuildFacing();
    void rebuildLens();
    void rebuildChoices();
    // The camera whose sizes and frame rates are shown: the chosen lens, or the
    // first camera facing the chosen way. nullptr until the phone was asked.
    const CameraInfo* chosenCamera() const;
    bool listIsCurrent() const;
    void refreshNotice();
    void refreshDetails();

    CameraSession& m_session;
    CameraLister& m_lister;
    ScrcpyEnvironment& m_env;
    DeviceManager& m_devices;
    SettingsStore& m_store;
    AppSettings m_applied;  // the defaults the page was last set to
    bool m_defaultsDone = false;
    Guidance m_refusal;    // why the last Start click was refused

    QLabel* m_deviceLabel;
    StatusBadge* m_scrcpyBadge;
    StatusBadge* m_androidBadge;
    StatusBadge* m_sessionBadge;
    QLabel* m_camerasLabel;

    QComboBox* m_facing;
    QComboBox* m_lens;
    QComboBox* m_size;
    QComboBox* m_fps;
    QComboBox* m_bitrate;
    QComboBox* m_orientation;
    QCheckBox* m_microphone;
    QCheckBox* m_fullscreen;
    QCheckBox* m_onTop;
    QCheckBox* m_borderless;

    QPushButton* m_detectButton;
    QPushButton* m_startButton;
    QPushButton* m_stopButton;
    QPushButton* m_restartButton;
    QLabel* m_hint;

    Card* m_detailsCard;
    QPlainTextEdit* m_details;
};

} // namespace scrism
