#pragma once

#include "adb/ConnectionService.h"

#include <QDialog>

class QPushButton;

namespace scrism {

class NoticeBox;
class QrCodeView;

// Shows the QR code for "Pair device with QR code" of the phone's Wireless debugging screen and
// follows the pairing: waiting for the scan, pairing, done. The work itself is the
// ConnectionService's; this dialog only shows its state. It closes by itself when the pairing
// worked. Closing it earlier cancels the wait.
class QrPairDialog : public QDialog {
    Q_OBJECT
public:
    explicit QrPairDialog(ConnectionService& service, QWidget* parent = nullptr);

    // Asks the service for a new code. Called once after the dialog was made, and by the
    // "New QR code" button.
    void start();

    QrCodeView* codeView() const { return m_code; }
    NoticeBox* status() const { return m_status; }
    QPushButton* newCodeButton() const { return m_newCode; }

    void reject() override;

private:
    void onFinished(const ConnectionService::Outcome& outcome);

    ConnectionService& m_service;
    QrCodeView* m_code = nullptr;
    NoticeBox* m_status = nullptr;
    QPushButton* m_newCode = nullptr;
    QPushButton* m_close = nullptr;
};

} // namespace scrism
