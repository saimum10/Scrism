#pragma once

#include "SectionPage.h"
#include "adb/ConnectionService.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTabWidget;

namespace scrism {

class DeviceList;
class DeviceManager;
class NoticeBox;
class SettingsStore;
class StatusBadge;

// USB devices, Wireless debugging (pair, connect, scan the network) and the
// classic TCP/IP workflow. All adb work happens in ConnectionService and
// DeviceManager; this page only collects input and shows results.
class ConnectionPage : public SectionPage {
    Q_OBJECT
public:
    enum Tab { TabUsb, TabWireless, TabTcpip };

    ConnectionPage(DeviceManager& devices, ConnectionService& service, SettingsStore& store,
                   QWidget* parent = nullptr);

    QTabWidget* tabs() const { return m_tabs; }
    QPushButton* qrButton() const { return m_qrButton; }

protected:
    void changeEvent(QEvent* event) override;

private:
    QWidget* buildUsbTab();
    QWidget* buildWirelessTab();
    QWidget* buildTcpipTab();

    void updateState();
    void onFinished(const ConnectionService::Outcome& outcome);
    void rebuildFound();
    void useFoundService();
    void showLastEndpoint();
    void openQrDialog();
    void updateQrIcon();
    static void setEndpoint(QLineEdit* host, QLineEdit* port, const wifi::Endpoint& endpoint);

    DeviceManager& m_devices;
    ConnectionService& m_service;
    SettingsStore& m_store;

    QTabWidget* m_tabs = nullptr;

    // USB
    DeviceList* m_list = nullptr;
    QLabel* m_attention = nullptr;
    QPushButton* m_refresh = nullptr;
    QPushButton* m_disconnect = nullptr;
    QPushButton* m_reconnect = nullptr;

    // Wireless debugging
    StatusBadge* m_wifiBadge = nullptr;
    QLabel* m_wifiDetail = nullptr;
    QLabel* m_androidNote = nullptr;
    QLineEdit* m_pairHost = nullptr;
    QLineEdit* m_pairPort = nullptr;
    QLineEdit* m_pairCode = nullptr;
    QPushButton* m_pairButton = nullptr;
    QPushButton* m_qrButton = nullptr;
    QLineEdit* m_connectHost = nullptr;
    QLineEdit* m_connectPort = nullptr;
    QPushButton* m_connectButton = nullptr;
    QPushButton* m_wifiDisconnect = nullptr;
    QPushButton* m_wifiReconnect = nullptr;
    QPushButton* m_scanButton = nullptr;
    QListWidget* m_found = nullptr;
    NoticeBox* m_wirelessResult = nullptr;

    // TCP/IP
    QLabel* m_tcpPhone = nullptr;
    QLineEdit* m_tcpHost = nullptr;
    QLineEdit* m_tcpPort = nullptr;
    QPushButton* m_tcpDetect = nullptr;
    QPushButton* m_tcpSwitch = nullptr;
    NoticeBox* m_tcpResult = nullptr;
};

} // namespace scrism
