#pragma once

#include "SectionPage.h"
#include "core/AppPaths.h"
#include "core/Settings.h"

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace scrism {

class SettingsStore;

class SettingsPage : public SectionPage {
    Q_OBJECT
public:
    SettingsPage(SettingsStore& store, const AppPaths& paths, QWidget* parent = nullptr);

    bool isDirty() const;

signals:
    void saved();

private slots:
    void save();
    void revert();
    void resetToDefaults();
    void updateButtons();

private:
    void show(const AppSettings& settings);
    AppSettings collect() const;

    SettingsStore& m_store;
    QComboBox* m_theme;
    QComboBox* m_maxSize;
    QComboBox* m_fps;
    QComboBox* m_bitrate;
    QComboBox* m_camera;
    QComboBox* m_connection;
    QCheckBox* m_alwaysOnTop;
    QCheckBox* m_borderless;
    QCheckBox* m_fullscreen;
    QCheckBox* m_adbSystem;
    QSpinBox* m_adbPort;
    QLineEdit* m_adbPath;
    QLineEdit* m_scrcpyPath;
    QComboBox* m_logLevel;
    QComboBox* m_logFiles;
    QPushButton* m_saveButton;
    QPushButton* m_revertButton;
};

} // namespace scrism
