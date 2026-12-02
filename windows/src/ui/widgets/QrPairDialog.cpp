#include "QrPairDialog.h"

#include "ui/widgets/NoticeBox.h"
#include "ui/widgets/QrCodeView.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace scrism {

QrPairDialog::QrPairDialog(ConnectionService& service, QWidget* parent)
    : QDialog(parent), m_service(service) {
    setObjectName(QStringLiteral("QrPairDialog"));
    setWindowTitle(tr("Pair with QR code"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);

    auto* title = new QLabel(tr("Pair with QR code"));
    title->setObjectName(QStringLiteral("CardTitle"));
    layout->addWidget(title);

    auto* steps = new QLabel(
        tr("On the phone: Settings > Developer options > Wireless debugging > Pair device with "
           "QR code, then point the camera at this code. The phone and this computer must be on "
           "the same Wi-Fi."));
    steps->setObjectName(QStringLiteral("Muted"));
    steps->setWordWrap(true);
    layout->addWidget(steps);

    m_code = new QrCodeView();
    layout->addWidget(m_code, 1, Qt::AlignHCenter);

    m_status = new NoticeBox();
    layout->addWidget(m_status);

    auto* buttons = new QHBoxLayout();
    m_newCode = new QPushButton(tr("New QR code"));
    m_newCode->setObjectName(QStringLiteral("QrNewCodeButton"));
    m_newCode->setProperty("primary", true);
    m_newCode->hide();
    m_close = new QPushButton(tr("Close"));
    m_close->setObjectName(QStringLiteral("QrCloseButton"));
    buttons->addStretch(1);
    buttons->addWidget(m_newCode);
    buttons->addWidget(m_close);
    layout->addLayout(buttons);

    connect(m_close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_newCode, &QPushButton::clicked, this, &QrPairDialog::start);
    connect(&m_service, &ConnectionService::qrPairingStarted, this, [this](const QString& payload) {
        m_code->setText(payload);
        m_newCode->hide();
        m_status->setNotice(tr("Waiting for the phone to scan the code..."),
                            NoticeBox::Kind::Info);
    });
    connect(&m_service, &ConnectionService::qrPhoneFound, this, [this](const QString& host) {
        m_status->setNotice(tr("The phone scanned the code (%1). Pairing...").arg(host),
                            NoticeBox::Kind::Info);
    });
    connect(&m_service, &ConnectionService::finished, this, &QrPairDialog::onFinished);
}

void QrPairDialog::start() {
    m_service.startQrPairing();
}

void QrPairDialog::reject() {
    m_service.cancelQrPairing();
    QDialog::reject();
}

void QrPairDialog::onFinished(const ConnectionService::Outcome& outcome) {
    if (outcome.task != ConnectionService::Task::QrPair) {
        return;
    }
    if (outcome.ok) {
        accept();
        return;
    }
    // A code that did not lead to a pairing is not shown any more.
    m_code->setText(QString());
    m_status->setNotice(outcome.guidance.text(), NoticeBox::Kind::Warning);
    m_newCode->show();
}

} // namespace scrism
