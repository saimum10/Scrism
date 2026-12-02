#include "ConnectionPage.h"

#include "adb/DeviceManager.h"
#include "core/SettingsStore.h"
#include "ui/Icons.h"
#include "ui/widgets/DeviceList.h"
#include "ui/widgets/FormHelpers.h"
#include "ui/widgets/NoticeBox.h"
#include "ui/widgets/QrPairDialog.h"
#include "ui/widgets/StatusBadge.h"

#include <QEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QTabWidget>
#include <QVBoxLayout>

namespace scrism {

namespace {

// Typing is limited to what can become an IPv4 address; whether it is complete is
// checked by wifi::isValidIpv4 before anything is sent.
QLineEdit* ipField(const QString& objectName, QWidget* parent) {
    auto* edit = new QLineEdit(parent);
    edit->setObjectName(objectName);
    edit->setPlaceholderText(QStringLiteral("192.168.0.10"));
    const QString octet = QStringLiteral("(25[0-5]|2[0-4][0-9]|1?[0-9]{1,2})");
    edit->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("^%1(\\.%1){0,3}\\.?$").arg(octet)), edit));
    return edit;
}

QLineEdit* portField(const QString& objectName, const QString& placeholder, QWidget* parent) {
    auto* edit = new QLineEdit(parent);
    edit->setObjectName(objectName);
    edit->setPlaceholderText(placeholder);
    edit->setValidator(new QIntValidator(1, 65535, edit));
    return edit;
}

QLabel* hint(const QString& text) {
    auto* label = new QLabel(text);
    label->setObjectName(QStringLiteral("Muted"));
    label->setWordWrap(true);
    return label;
}

QPushButton* button(const QString& text, const QString& objectName) {
    auto* b = new QPushButton(text);
    b->setObjectName(objectName);
    return b;
}

constexpr int kKindRole = Qt::UserRole + 1;
constexpr int kHostRole = Qt::UserRole + 2;
constexpr int kPortRole = Qt::UserRole + 3;

QString kindText(wifi::Service::Kind kind) {
    switch (kind) {
        case wifi::Service::Kind::Pairing:
            return QObject::tr("Pairing");
        case wifi::Service::Kind::Connect:
            return QObject::tr("Connect");
        case wifi::Service::Kind::Legacy:
            break;
    }
    return QObject::tr("TCP/IP");
}

} // namespace

ConnectionPage::ConnectionPage(DeviceManager& devices, ConnectionService& service,
                               SettingsStore& store, QWidget* parent)
    : SectionPage(tr("Connection"), tr("Connect an Android device over USB or Wi-Fi."), parent),
      m_devices(devices),
      m_service(service),
      m_store(store) {
    m_tabs = new QTabWidget();
    m_tabs->addTab(buildUsbTab(), tr("USB"));
    m_tabs->addTab(buildWirelessTab(), tr("Wireless debugging"));
    m_tabs->addTab(buildTcpipTab(), tr("TCP/IP"));
    content()->addWidget(m_tabs, 1);

    if (m_store.settings().connection == ConnectionMode::Wifi) {
        m_tabs->setCurrentIndex(TabWireless);
    }

    // USB tab
    connect(m_refresh, &QPushButton::clicked, &m_devices, &DeviceManager::refresh);
    connect(m_reconnect, &QPushButton::clicked, this, [this] {
        const QString serial = m_devices.selectedSerial();
        if (!serial.isEmpty()) {
            m_devices.reconnectDevice(serial);
        }
    });
    connect(m_disconnect, &QPushButton::clicked, this, [this] {
        const QString serial = m_devices.selectedSerial();
        if (!serial.isEmpty()) {
            m_devices.disconnectDevice(serial);
        }
    });

    // Wireless debugging tab
    connect(m_pairButton, &QPushButton::clicked, this, [this] {
        m_service.pair(m_pairHost->text(), m_pairPort->text().toInt(), m_pairCode->text());
    });
    connect(m_qrButton, &QPushButton::clicked, this, &ConnectionPage::openQrDialog);
    connect(m_connectButton, &QPushButton::clicked, this, [this] {
        m_service.connectTo(m_connectHost->text(), m_connectPort->text().toInt());
    });
    connect(m_wifiReconnect, &QPushButton::clicked, &m_service, &ConnectionService::reconnect);
    connect(m_wifiDisconnect, &QPushButton::clicked, this, [this] {
        const QString serial = m_devices.selectedSerial();
        if (!serial.isEmpty()) {
            m_devices.disconnectDevice(serial);
        }
    });
    connect(m_scanButton, &QPushButton::clicked, &m_service, &ConnectionService::discover);
    connect(m_found, &QListWidget::currentItemChanged, this, [this] { useFoundService(); });

    // TCP/IP tab
    connect(m_tcpDetect, &QPushButton::clicked, this, [this] {
        m_service.detectAddress(m_devices.selectedSerial());
    });
    connect(m_tcpSwitch, &QPushButton::clicked, this, [this] {
        m_service.enableTcpip(m_devices.selectedSerial(), m_tcpHost->text(),
                              m_tcpPort->text().toInt());
    });

    const QList<QLineEdit*> fields = {m_pairHost,    m_pairPort,    m_pairCode, m_connectHost,
                                      m_connectPort, m_tcpHost,     m_tcpPort};
    for (QLineEdit* field : fields) {
        connect(field, &QLineEdit::textChanged, this, [this] { updateState(); });
    }

    connect(&m_devices, &DeviceManager::devicesChanged, this, &ConnectionPage::updateState);
    connect(&m_devices, &DeviceManager::selectionChanged, this, &ConnectionPage::updateState);
    connect(&m_devices, &DeviceManager::serverStateChanged, this, &ConnectionPage::updateState);
    connect(&m_service, &ConnectionService::busyChanged, this, &ConnectionPage::updateState);
    connect(&m_service, &ConnectionService::finished, this, &ConnectionPage::onFinished);
    connect(&m_service, &ConnectionService::servicesChanged, this, &ConnectionPage::rebuildFound);
    connect(&m_service, &ConnectionService::lastEndpointChanged, this,
            &ConnectionPage::showLastEndpoint);
    connect(&m_service, &ConnectionService::addressDetected, this,
            [this](const QString& host) { m_tcpHost->setText(host); });

    showLastEndpoint();
    updateState();
}

QWidget* ConnectionPage::buildUsbTab() {
    auto* usb = new QWidget();
    auto* layout = new QVBoxLayout(usb);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->addWidget(new QLabel(tr("Detected devices")));
    m_list = new DeviceList(m_devices);
    layout->addWidget(m_list, 1);
    m_attention = new QLabel();
    m_attention->setObjectName(QStringLiteral("Muted"));
    m_attention->setWordWrap(true);
    m_attention->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_attention);
    auto* buttons = new QHBoxLayout();
    m_refresh = new QPushButton(tr("Refresh"));
    m_disconnect = new QPushButton(tr("Disconnect"));
    m_reconnect = new QPushButton(tr("Reconnect"));
    buttons->addWidget(m_refresh);
    buttons->addWidget(m_disconnect);
    buttons->addWidget(m_reconnect);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    return usb;
}

QWidget* ConnectionPage::buildWirelessTab() {
    auto* tab = new QWidget();
    auto* layout = new QVBoxLayout(tab);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto* statusRow = new QHBoxLayout();
    auto* statusName = new QLabel(tr("Wi-Fi status"));
    statusName->setObjectName(QStringLiteral("Muted"));
    m_wifiBadge = new StatusBadge();
    m_wifiDetail = new QLabel();
    m_wifiDetail->setObjectName(QStringLiteral("Muted"));
    m_wifiDetail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusRow->addWidget(statusName);
    statusRow->addWidget(m_wifiBadge);
    statusRow->addWidget(m_wifiDetail, 1);
    layout->addLayout(statusRow);

    layout->addWidget(
        hint(tr("On the phone: Settings > Developer options > Wireless debugging. Pair once with "
                "the pairing code, then connect with the address shown on the main Wireless "
                "debugging screen. The two ports are different.")));
    m_androidNote = hint(QString());
    m_androidNote->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_androidNote);

    auto* pairTitle = new QLabel(tr("1. Pair (once for each computer)"));
    pairTitle->setObjectName(QStringLiteral("CardTitle"));
    auto* pairHeader = new QHBoxLayout();
    pairHeader->addWidget(pairTitle);
    pairHeader->addStretch(1);
    m_qrButton = new QPushButton();
    m_qrButton->setObjectName(QStringLiteral("QrPairButton"));
    m_qrButton->setAccessibleName(tr("Pair with QR code"));
    m_qrButton->setIconSize(QSize(20, 20));
    pairHeader->addWidget(m_qrButton);
    layout->addLayout(pairHeader);
    updateQrIcon();
    auto* pairForm = form::makeForm(this);
    m_pairHost = ipField(QStringLiteral("PairHost"), this);
    m_pairPort = portField(QStringLiteral("PairPort"), QStringLiteral("37000"), this);
    m_pairCode = new QLineEdit();
    m_pairCode->setObjectName(QStringLiteral("PairCode"));
    m_pairCode->setPlaceholderText(QStringLiteral("123456"));
    m_pairCode->setMaxLength(6);
    m_pairCode->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("^[0-9]{0,6}$")), m_pairCode));
    form::addRow(pairForm, tr("Pairing IP address"), m_pairHost);
    form::addRow(pairForm, tr("Pairing port"), m_pairPort);
    form::addRow(pairForm, tr("Pairing code"), m_pairCode);
    layout->addLayout(pairForm);
    m_pairButton = button(tr("Pair"), QStringLiteral("PairButton"));
    m_pairButton->setProperty("primary", true);
    layout->addWidget(m_pairButton, 0, Qt::AlignLeft);

    auto* connectTitle = new QLabel(tr("2. Connect"));
    connectTitle->setObjectName(QStringLiteral("CardTitle"));
    layout->addWidget(connectTitle);
    auto* connectForm = form::makeForm(this);
    m_connectHost = ipField(QStringLiteral("ConnectHost"), this);
    m_connectPort = portField(QStringLiteral("ConnectPort"), QStringLiteral("41123"), this);
    form::addRow(connectForm, tr("IP address"), m_connectHost);
    form::addRow(connectForm, tr("Connection port"), m_connectPort);
    layout->addLayout(connectForm);
    auto* buttons = new QHBoxLayout();
    m_connectButton = button(tr("Connect"), QStringLiteral("ConnectButton"));
    m_connectButton->setProperty("primary", true);
    m_wifiDisconnect = button(tr("Disconnect Wi-Fi"), QStringLiteral("WifiDisconnectButton"));
    m_wifiReconnect = button(tr("Reconnect last"), QStringLiteral("WifiReconnectButton"));
    m_wifiReconnect->setToolTip(
        tr("Connect again to the selected Wi-Fi device, or to the last one that worked."));
    buttons->addWidget(m_connectButton);
    buttons->addWidget(m_wifiDisconnect);
    buttons->addWidget(m_wifiReconnect);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    auto* findTitle = new QLabel(tr("Phones found on the network"));
    findTitle->setObjectName(QStringLiteral("CardTitle"));
    layout->addWidget(findTitle);
    m_found = new QListWidget();
    m_found->setObjectName(QStringLiteral("FoundList"));
    m_found->setMinimumHeight(70);
    m_found->setMaximumHeight(120);
    layout->addWidget(m_found);
    auto* scanRow = new QHBoxLayout();
    m_scanButton = button(tr("Scan network"), QStringLiteral("ScanButton"));
    m_scanButton->setToolTip(
        tr("Ask adb which phones announce Wireless debugging. Choosing one fills in its "
           "address and port."));
    scanRow->addWidget(m_scanButton);
    scanRow->addStretch(1);
    layout->addLayout(scanRow);

    m_wirelessResult = new NoticeBox();
    layout->addWidget(m_wirelessResult);
    layout->addStretch(1);
    return tab;
}

QWidget* ConnectionPage::buildTcpipTab() {
    auto* tab = new QWidget();
    auto* layout = new QVBoxLayout(tab);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    layout->addWidget(
        hint(tr("Works with every Android version, but needs a USB cable once: select the phone "
                "on the USB tab, then switch it to TCP/IP mode. The mode is lost when the phone "
                "restarts.")));

    auto* tcpForm = form::makeForm(this);
    m_tcpPhone = new QLabel();
    m_tcpPhone->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_tcpHost = ipField(QStringLiteral("TcpipHost"), this);
    m_tcpHost->setPlaceholderText(tr("Read from the phone"));
    m_tcpPort = portField(QStringLiteral("TcpipPort"), QStringLiteral("5555"), this);
    m_tcpPort->setText(QStringLiteral("5555"));
    form::addRow(tcpForm, tr("USB phone"), m_tcpPhone);
    form::addRow(tcpForm, tr("IP address"), m_tcpHost);
    form::addRow(tcpForm, tr("Port"), m_tcpPort);
    layout->addLayout(tcpForm);

    auto* buttons = new QHBoxLayout();
    m_tcpDetect = button(tr("Detect address"), QStringLiteral("TcpipDetectButton"));
    m_tcpDetect->setToolTip(tr("Read the Wi-Fi address of the phone through the USB cable."));
    m_tcpSwitch = button(tr("Switch to TCP/IP and connect"), QStringLiteral("TcpipSwitchButton"));
    m_tcpSwitch->setProperty("primary", true);
    buttons->addWidget(m_tcpDetect);
    buttons->addWidget(m_tcpSwitch);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    m_tcpResult = new NoticeBox();
    layout->addWidget(m_tcpResult);
    layout->addStretch(1);
    return tab;
}

void ConnectionPage::updateQrIcon() {
    const QColor color = palette().color(QPalette::ButtonText);
    m_qrButton->setIcon(icons::load(QStringLiteral("qr"), color));
}

void ConnectionPage::changeEvent(QEvent* event) {
    SectionPage::changeEvent(event);
    if (m_qrButton && (event->type() == QEvent::PaletteChange ||
                       event->type() == QEvent::ApplicationPaletteChange)) {
        updateQrIcon();
    }
}

// The QR code of the pairing dialog replaces typing address, port and code.
void ConnectionPage::openQrDialog() {
    auto* dialog = new QrPairDialog(m_service, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
    dialog->start();
}

void ConnectionPage::setEndpoint(QLineEdit* host, QLineEdit* port,
                                 const wifi::Endpoint& endpoint) {
    host->setText(endpoint.host);
    port->setText(endpoint.port > 0 ? QString::number(endpoint.port) : QString());
}

void ConnectionPage::showLastEndpoint() {
    const wifi::Endpoint last = m_service.lastEndpoint();
    if (last.isValid()) {
        setEndpoint(m_connectHost, m_connectPort, last);
    }
}

void ConnectionPage::rebuildFound() {
    m_found->blockSignals(true);
    m_found->clear();
    for (const wifi::Service& s : m_service.services()) {
        auto* item = new QListWidgetItem(
            QStringLiteral("%1  \u00b7  %2  \u00b7  %3")
                .arg(kindText(s.kind), s.endpoint.toString(), s.name),
            m_found);
        item->setData(kKindRole, static_cast<int>(s.kind));
        item->setData(kHostRole, s.endpoint.host);
        item->setData(kPortRole, s.endpoint.port);
    }
    m_found->blockSignals(false);
}

// Choosing a found service fills in the fields it belongs to.
void ConnectionPage::useFoundService() {
    const QListWidgetItem* item = m_found->currentItem();
    if (!item) {
        return;
    }
    wifi::Endpoint e;
    e.host = item->data(kHostRole).toString();
    e.port = item->data(kPortRole).toInt();
    if (item->data(kKindRole).toInt() == static_cast<int>(wifi::Service::Kind::Pairing)) {
        setEndpoint(m_pairHost, m_pairPort, e);
        m_pairCode->setFocus();
    } else {
        setEndpoint(m_connectHost, m_connectPort, e);
    }
}

void ConnectionPage::onFinished(const ConnectionService::Outcome& o) {
    using Task = ConnectionService::Task;
    using Kind = NoticeBox::Kind;
    NoticeBox* box = (o.task == Task::Tcpip || o.task == Task::DetectAddress) ? m_tcpResult
                                                                              : m_wirelessResult;
    if (o.ok) {
        QString text = o.message;
        if (o.task == Task::Pair || o.task == Task::QrPair) {
            text += tr(". Now connect with the IP address and port from the main Wireless "
                       "debugging screen.");
            m_pairCode->clear();
            // The phone usually keeps its address; its connection port is known if a scan saw it.
            m_connectHost->setText(o.endpoint.host);
            for (const wifi::Service& s : m_service.services()) {
                if (s.kind == wifi::Service::Kind::Connect && s.endpoint.host == o.endpoint.host) {
                    m_connectPort->setText(QString::number(s.endpoint.port));
                    break;
                }
            }
        }
        box->setNotice(text, Kind::Ok);
        return;
    }
    using wifi::Failure;
    const bool soft = o.failure == Failure::DeviceUnauthorized ||
                      o.failure == Failure::DeviceOffline || o.failure == Failure::NotListed ||
                      o.failure == Failure::NothingFound || o.failure == Failure::QrTimeout;
    box->setNotice(o.guidance.text(), soft ? Kind::Warning : Kind::Error);
}

void ConnectionPage::updateState() {
    using Task = ConnectionService::Task;

    // ---- USB tab: server problems are a banner, device problems sit next to the list
    if (m_devices.serverState() == DeviceManager::ServerState::Failed) {
        setNotice(m_devices.serverGuidance().text(), NoticeKind::Error);
    } else {
        clearNotice();
    }
    const Guidance g = m_devices.attention();
    m_attention->setText(m_devices.serverState() == DeviceManager::ServerState::Failed
                             ? QString()
                             : g.text());
    m_attention->setVisible(!m_attention->text().isEmpty());

    const bool running = m_devices.serverState() == DeviceManager::ServerState::Running;
    m_refresh->setEnabled(m_devices.serverState() != DeviceManager::ServerState::Starting);

    const AdbDevice selected = m_devices.selectedDevice();
    const bool present = m_devices.hasSelection() && selected.state != DeviceState::Disconnected;
    m_reconnect->setEnabled(running && present);
    const bool isWifi = present && selected.transport() == TransportType::Network;
    m_disconnect->setEnabled(running && isWifi);
    m_disconnect->setToolTip(present && !isWifi ? tr("USB devices are disconnected by unplugging "
                                                   "the cable.")
                                              : QString());

    // ---- Wireless debugging tab
    int wifiTotal = 0;
    int wifiReady = 0;
    QString wifiName;
    for (const AdbDevice& d : m_devices.devices()) {
        if (d.transport() != TransportType::Network) {
            continue;
        }
        ++wifiTotal;
        if (d.isOnline()) {
            ++wifiReady;
            if (wifiName.isEmpty()) {
                wifiName = QStringLiteral("%1  \u00b7  %2").arg(d.fullName(), d.serial);
            }
        }
    }
    if (wifiReady > 0) {
        m_wifiBadge->setStatus(tr("Connected"), StatusBadge::Kind::Ok);
        m_wifiDetail->setText(wifiName);
    } else if (wifiTotal > 0) {
        m_wifiBadge->setStatus(tr("Needs attention"), StatusBadge::Kind::Warning);
        m_wifiDetail->setText(tr("A Wi-Fi device is listed but not ready; see the USB tab."));
    } else {
        m_wifiBadge->setStatus(tr("Not connected"), StatusBadge::Kind::Neutral);
        const wifi::Endpoint last = m_service.lastEndpoint();
        m_wifiDetail->setText(last.isValid() ? tr("Last connection: %1").arg(last.toString())
                                             : QString());
    }

    const Guidance warning = m_service.androidWarning();
    m_androidNote->setText(warning.text());
    m_androidNote->setVisible(!warning.isEmpty());

    const bool idle = !m_service.busy();
    const bool ready = idle && !m_service.blocker().has_value();
    const auto pairingBlock = m_service.pairingBlocker();
    const bool pairInput = wifi::isValidIpv4(m_pairHost->text()) &&
                           wifi::isValidPort(m_pairPort->text().toInt()) &&
                           wifi::isValidPairingCode(m_pairCode->text());
    m_pairButton->setEnabled(ready && !pairingBlock && pairInput);
    m_pairButton->setToolTip(pairingBlock ? pairingBlock->guidance.text() : QString());
    m_qrButton->setEnabled(ready && !pairingBlock);
    m_qrButton->setToolTip(pairingBlock ? pairingBlock->guidance.text()
                                        : tr("Pair with a QR code: the phone scans it, no IP "
                                             "address, port or code to type."));
    m_connectButton->setEnabled(ready && wifi::isValidIpv4(m_connectHost->text()) &&
                                wifi::isValidPort(m_connectPort->text().toInt()));
    m_wifiReconnect->setEnabled(ready && m_service.reconnectTarget().isValid());
    m_wifiDisconnect->setEnabled(running && isWifi);
    m_scanButton->setEnabled(ready);

    // ---- TCP/IP tab
    const bool usbPhone = present && selected.isOnline() &&
                          selected.transport() != TransportType::Network;
    m_tcpPhone->setText(usbPhone ? QStringLiteral("%1  \u00b7  %2").arg(selected.fullName(),
                                                                          selected.serial)
                                 : tr("No USB phone selected"));
    m_tcpDetect->setEnabled(ready && usbPhone);
    m_tcpSwitch->setEnabled(ready && usbPhone && wifi::isValidPort(m_tcpPort->text().toInt()) &&
                            (m_tcpHost->text().trimmed().isEmpty() ||
                             wifi::isValidIpv4(m_tcpHost->text())));

    // ---- progress of the running task
    switch (m_service.task()) {
        case Task::Pair:
            m_wirelessResult->setNotice(tr("Pairing..."), NoticeBox::Kind::Info);
            break;
        case Task::Connect:
            m_wirelessResult->setNotice(tr("Connecting..."), NoticeBox::Kind::Info);
            break;
        case Task::Discover:
            m_wirelessResult->setNotice(tr("Looking for phones on the network..."),
                                        NoticeBox::Kind::Info);
            break;
        case Task::Tcpip:
            m_tcpResult->setNotice(tr("Switching the phone to TCP/IP mode and connecting..."),
                                   NoticeBox::Kind::Info);
            break;
        case Task::DetectAddress:
            m_tcpResult->setNotice(tr("Reading the address of the phone..."),
                                   NoticeBox::Kind::Info);
            break;
        case Task::QrPair: // the QR dialog shows this one
        case Task::None:
            break;
    }
}

} // namespace scrism
