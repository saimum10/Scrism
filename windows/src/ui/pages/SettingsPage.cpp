#include "SettingsPage.h"

#include "core/SettingsStore.h"
#include "ui/widgets/Card.h"
#include "ui/widgets/FormHelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QUrl>

namespace scrism {

namespace {

QLabel* pathLabel(const QString& path) {
    auto* label =
        new QLabel(path.isEmpty() ? QObject::tr("Not available") : QDir::toNativeSeparators(path));
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    return label;
}

} // namespace

SettingsPage::SettingsPage(SettingsStore& store, const AppPaths& paths, QWidget* parent)
    : SectionPage(tr("Settings"), tr("Defaults used for new sessions and application behavior."),
                  parent),
      m_store(store) {
    // Appearance
    auto* appearance = new Card(tr("Appearance"));
    auto* appearanceForm = form::makeForm(this);
    m_theme = new QComboBox();
    m_theme->addItem(tr("Follow system"), static_cast<int>(ThemeMode::System));
    m_theme->addItem(tr("Light"), static_cast<int>(ThemeMode::Light));
    m_theme->addItem(tr("Dark"), static_cast<int>(ThemeMode::Dark));
    form::addRow(appearanceForm, tr("Theme"), m_theme);
    appearance->body()->addLayout(appearanceForm);
    content()->addWidget(appearance);

    // Video defaults
    auto* video = new Card(tr("Video defaults"));
    auto* videoForm = form::makeForm(this);
    m_maxSize = new QComboBox();
    form::fillMaxSize(m_maxSize);
    m_fps = new QComboBox();
    form::fillFps(m_fps);
    m_bitrate = new QComboBox();
    form::fillBitrate(m_bitrate);
    form::addRow(videoForm, tr("Resolution"), m_maxSize);
    form::addRow(videoForm, tr("Frame rate"), m_fps);
    form::addRow(videoForm, tr("Bitrate"), m_bitrate);
    video->body()->addLayout(videoForm);
    content()->addWidget(video);

    // Device defaults
    auto* device = new Card(tr("Device defaults"));
    auto* deviceForm = form::makeForm(this);
    m_camera = new QComboBox();
    m_camera->addItem(tr("Back camera"), static_cast<int>(CameraFacing::Back));
    m_camera->addItem(tr("Front camera"), static_cast<int>(CameraFacing::Front));
    m_connection = new QComboBox();
    m_connection->addItem(tr("USB"), static_cast<int>(ConnectionMode::Usb));
    m_connection->addItem(tr("Wi-Fi"), static_cast<int>(ConnectionMode::Wifi));
    form::addRow(deviceForm, tr("Camera"), m_camera);
    form::addRow(deviceForm, tr("Connection"), m_connection);
    device->body()->addLayout(deviceForm);
    content()->addWidget(device);

    // ADB
    auto* adb = new Card(tr("ADB"));
    m_adbSystem = new QCheckBox(tr("Use the system ADB server"));
    adb->body()->addWidget(m_adbSystem);
    auto* adbForm = form::makeForm(this);
    m_adbPort = new QSpinBox();
    m_adbPort->setRange(limits::kAdbPortMin, limits::kAdbPortMax);
    m_adbPath = new QLineEdit();
    m_adbPath->setPlaceholderText(tr("Automatic (bundled adb, then PATH)"));
    m_adbPath->setClearButtonEnabled(true);
    form::addRow(adbForm, tr("Server port"), m_adbPort);
    form::addRow(adbForm, tr("adb program"), m_adbPath);
    adb->body()->addLayout(adbForm);
    auto* adbHint = new QLabel(tr("By default Scrism runs its own adb server on this port, so it "
                                  "never interferes with another adb on this computer. Changes "
                                  "restart the ADB connection."));
    adbHint->setObjectName(QStringLiteral("Muted"));
    adbHint->setWordWrap(true);
    adb->body()->addWidget(adbHint);
    content()->addWidget(adb);

    // scrcpy
    auto* scrcpy = new Card(tr("scrcpy"));
    auto* scrcpyForm = form::makeForm(this);
    m_scrcpyPath = new QLineEdit();
    m_scrcpyPath->setPlaceholderText(tr("Automatic (bundled scrcpy, then PATH)"));
    m_scrcpyPath->setClearButtonEnabled(true);
    form::addRow(scrcpyForm, tr("scrcpy program"), m_scrcpyPath);
    scrcpy->body()->addLayout(scrcpyForm);
    auto* scrcpyHint = new QLabel(tr("scrcpy draws the phone screen and camera. Scrism only starts "
                                     "and controls it. Changes make Scrism check the program "
                                     "again."));
    scrcpyHint->setObjectName(QStringLiteral("Muted"));
    scrcpyHint->setWordWrap(true);
    scrcpy->body()->addWidget(scrcpyHint);
    content()->addWidget(scrcpy);

    // Preview window
    auto* preview = new Card(tr("Preview window"));
    m_alwaysOnTop = new QCheckBox(tr("Keep on top of other windows"));
    m_borderless = new QCheckBox(tr("Hide window border"));
    m_fullscreen = new QCheckBox(tr("Start in fullscreen"));
    preview->body()->addWidget(m_alwaysOnTop);
    preview->body()->addWidget(m_borderless);
    preview->body()->addWidget(m_fullscreen);
    content()->addWidget(preview);

    // Logging
    auto* logging = new Card(tr("Logging"));
    auto* loggingForm = form::makeForm(this);
    m_logLevel = new QComboBox();
    m_logLevel->addItem(tr("Debug"), static_cast<int>(LogLevel::Debug));
    m_logLevel->addItem(tr("Info"), static_cast<int>(LogLevel::Info));
    m_logLevel->addItem(tr("Warnings and errors"), static_cast<int>(LogLevel::Warning));
    m_logLevel->addItem(tr("Errors only"), static_cast<int>(LogLevel::Error));
    m_logFiles = new QComboBox();
    for (int n = limits::kLogFilesMin; n <= limits::kLogFilesMax; ++n) {
        m_logFiles->addItem(tr("%n file(s)", nullptr, n), n);
    }
    form::addRow(loggingForm, tr("Detail"), m_logLevel);
    form::addRow(loggingForm, tr("Keep"), m_logFiles);
    logging->body()->addLayout(loggingForm);
    content()->addWidget(logging);

    // Storage
    auto* storage = new Card(tr("Storage"));
    auto* storageForm = form::makeForm(this);
    form::addRow(storageForm, tr("Configuration"), pathLabel(m_store.filePath()));
    form::addRow(storageForm, tr("Logs"), pathLabel(paths.logDir));
    form::addRow(storageForm, tr("Screenshots"), pathLabel(paths.screenshotsDir));
    storage->body()->addLayout(storageForm);
    auto* openRow = new QHBoxLayout();
    auto* openButton = new QPushButton(tr("Open data folder"));
    openButton->setEnabled(paths.usable());
    const QString dataDir = paths.dataDir;
    connect(openButton, &QPushButton::clicked, this,
            [dataDir] { QDesktopServices::openUrl(QUrl::fromLocalFile(dataDir)); });
    openRow->addWidget(openButton);
    openRow->addStretch(1);
    storage->body()->addLayout(openRow);
    content()->addWidget(storage);

    // Buttons
    auto* buttons = new QHBoxLayout();
    auto* defaults = new QPushButton(tr("Restore defaults"));
    m_revertButton = new QPushButton(tr("Revert"));
    m_saveButton = new QPushButton(tr("Save"));
    m_saveButton->setProperty("primary", true); // the main action of the page
    m_saveButton->setDefault(true);
    buttons->addWidget(defaults);
    buttons->addStretch(1);
    buttons->addWidget(m_revertButton);
    buttons->addWidget(m_saveButton);
    content()->addLayout(buttons);
    content()->addStretch(1);

    connect(defaults, &QPushButton::clicked, this, &SettingsPage::resetToDefaults);
    connect(m_revertButton, &QPushButton::clicked, this, &SettingsPage::revert);
    connect(m_saveButton, &QPushButton::clicked, this, &SettingsPage::save);

    for (QComboBox* box :
         {m_theme, m_maxSize, m_fps, m_bitrate, m_camera, m_connection, m_logLevel, m_logFiles}) {
        connect(box, &QComboBox::currentIndexChanged, this, &SettingsPage::updateButtons);
    }
    for (QCheckBox* box : {m_alwaysOnTop, m_borderless, m_fullscreen, m_adbSystem}) {
        connect(box, &QCheckBox::toggled, this, &SettingsPage::updateButtons);
    }
    connect(m_adbPort, &QSpinBox::valueChanged, this, &SettingsPage::updateButtons);
    connect(m_adbPath, &QLineEdit::textChanged, this, &SettingsPage::updateButtons);
    connect(m_scrcpyPath, &QLineEdit::textChanged, this, &SettingsPage::updateButtons);

    if (!m_store.filePath().isEmpty()) {
        // nothing to warn about
    } else {
        setNotice(tr("There is no writable data folder. Changes apply until the application is "
                     "closed."),
                  NoticeKind::Warning);
    }

    show(m_store.settings());
}

AppSettings SettingsPage::collect() const {
    AppSettings s;
    s.theme = static_cast<ThemeMode>(m_theme->currentData().toInt());
    s.maxSize = form::currentValue(m_maxSize);
    s.fps = form::currentValue(m_fps);
    s.bitrateMbps = form::currentValue(m_bitrate);
    s.camera = static_cast<CameraFacing>(m_camera->currentData().toInt());
    s.connection = static_cast<ConnectionMode>(m_connection->currentData().toInt());
    s.previewAlwaysOnTop = m_alwaysOnTop->isChecked();
    s.previewBorderless = m_borderless->isChecked();
    s.previewFullscreen = m_fullscreen->isChecked();
    s.adbUseSystemServer = m_adbSystem->isChecked();
    s.adbServerPort = m_adbPort->value();
    s.adbPath = m_adbPath->text().trimmed();
    s.scrcpyPath = m_scrcpyPath->text().trimmed();
    s.logLevel = static_cast<LogLevel>(m_logLevel->currentData().toInt());
    s.logKeepFiles = m_logFiles->currentData().toInt();
    return s;
}

void SettingsPage::show(const AppSettings& s) {
    const QSignalBlocker block(this);
    // Block the individual widgets too: QSignalBlocker on the page does not
    // reach its children.
    const QList<QWidget*> widgets = {m_theme,      m_maxSize,    m_fps,         m_bitrate,
                                     m_camera,     m_connection, m_alwaysOnTop, m_borderless,
                                     m_fullscreen, m_logLevel,   m_logFiles,
                                     m_adbSystem,  m_adbPort,    m_adbPath,
                                     m_scrcpyPath};
    for (QWidget* w : widgets) {
        w->blockSignals(true);
    }

    m_theme->setCurrentIndex(m_theme->findData(static_cast<int>(s.theme)));
    form::selectValue(m_maxSize, s.maxSize, tr("%1 px").arg(s.maxSize));
    form::selectValue(m_fps, s.fps, tr("%1 fps").arg(s.fps));
    form::selectValue(m_bitrate, s.bitrateMbps, tr("%1 Mbps").arg(s.bitrateMbps));
    m_camera->setCurrentIndex(m_camera->findData(static_cast<int>(s.camera)));
    m_connection->setCurrentIndex(m_connection->findData(static_cast<int>(s.connection)));
    m_alwaysOnTop->setChecked(s.previewAlwaysOnTop);
    m_borderless->setChecked(s.previewBorderless);
    m_fullscreen->setChecked(s.previewFullscreen);
    m_adbSystem->setChecked(s.adbUseSystemServer);
    m_adbPort->setValue(s.adbServerPort);
    m_adbPath->setText(s.adbPath);
    m_scrcpyPath->setText(s.scrcpyPath);
    m_logLevel->setCurrentIndex(m_logLevel->findData(static_cast<int>(s.logLevel)));
    m_logFiles->setCurrentIndex(m_logFiles->findData(s.logKeepFiles));

    for (QWidget* w : widgets) {
        w->blockSignals(false);
    }
    updateButtons();
}

bool SettingsPage::isDirty() const {
    return collect() != m_store.settings();
}

void SettingsPage::updateButtons() {
    m_adbPort->setEnabled(!m_adbSystem->isChecked());
    const bool dirty = isDirty();
    m_saveButton->setEnabled(dirty);
    m_revertButton->setEnabled(dirty);
}

void SettingsPage::save() {
    const bool ok = m_store.save(collect());
    show(m_store.settings());
    if (ok) {
        clearNotice();
    } else {
        setNotice(tr("The settings could not be written to disk: %1").arg(m_store.lastError()),
                  NoticeKind::Error);
    }
    emit saved();
}

void SettingsPage::revert() {
    show(m_store.settings());
}

void SettingsPage::resetToDefaults() {
    show(AppSettings{});
}

} // namespace scrism
