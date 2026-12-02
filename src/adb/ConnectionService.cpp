#include "ConnectionService.h"

#include "AdbClient.h"
#include "DeviceManager.h"
#include "core/Logger.h"
#include "core/SettingsStore.h"

#include <QRandomGenerator>
#include <QTimer>

namespace scrism {

namespace {

constexpr auto kCategory = "wifi";

constexpr int kPairTimeoutMs = 30000;
constexpr int kConnectTimeoutMs = 15000;
constexpr int kTcpipTimeoutMs = 10000;
constexpr int kAddressTimeoutMs = 10000;
constexpr int kDiscoverTimeoutMs = 10000;
constexpr int kVerifyTimeoutMs = 6000;
// After "adb tcpip" the phone restarts its adb daemon; the first connects fail until it is back.
constexpr int kTcpipRestartDelayMs = 1500;
constexpr int kTcpipConnectAttempts = 6;
constexpr int kRetryDelayMs = 1000;
// The mDNS backend of adb needs a moment after the server started before it knows the phones.
constexpr int kDiscoverAttempts = 2;
constexpr int kDiscoverRetryDelayMs = 1500;
// QR pairing: how often adb is asked for the pairing service of the phone, how long the code
// stays valid, and the pause after pairing before the connection port is looked up.
constexpr int kQrPollMs = 2000;
constexpr int kQrTimeoutMs = 120000;
constexpr int kAfterPairDelayMs = 1200;
constexpr int kQrNameLength = 10;
constexpr int kQrPasswordLength = 12;

QString allText(const AdbResult& r) {
    return r.out + QLatin1Char('\n') + r.err;
}

wifi::Problem makeProblem(wifi::Failure kind, const QString& what, const QString& cause,
                          const QString& action) {
    wifi::Problem p;
    p.kind = kind;
    p.guidance = Guidance{what, cause, action};
    return p;
}

wifi::Problem notStarted(const AdbResult& r) {
    return makeProblem(wifi::Failure::Generic, QObject::tr("adb cannot be run."), r.failureText(),
                       QObject::tr("Check the adb file under Settings > ADB."));
}

wifi::Problem badAddress(bool pairing) {
    return makeProblem(
        wifi::Failure::BadAddress,
        pairing ? QObject::tr("The pairing IP address is not valid.")
                : QObject::tr("The IP address is not valid."),
        QObject::tr("An IP address is four numbers from 0 to 255 separated by dots, like "
                    "192.168.0.10."),
        pairing ? QObject::tr("Copy the IP address from the pairing dialog of the phone.")
                : QObject::tr("Copy the IP address from the Wireless debugging screen of the "
                              "phone, or from its status information."));
}

wifi::Problem badPort(bool pairing) {
    return makeProblem(
        wifi::Failure::BadPort,
        pairing ? QObject::tr("The pairing port is not valid.")
                : QObject::tr("The port is not valid."),
        QObject::tr("A port is a number from 1 to 65535."),
        pairing ? QObject::tr("Copy the port from the pairing dialog of the phone. It is not the "
                              "same as the connection port.")
                : QObject::tr("Copy the port from the Wireless debugging screen of the phone, or "
                              "use 5555 for the TCP/IP mode."));
}

// Letters and digits only, without look-alikes (0/O, 1/l/I): safe inside the QR text and
// readable if someone has to type the name.
QString randomText(int length) {
    static const QString alphabet =
        QStringLiteral("abcdefghjkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789");
    QString text;
    text.reserve(length);
    for (int i = 0; i < length; ++i) {
        text.append(alphabet.at(
            static_cast<int>(QRandomGenerator::system()->bounded(alphabet.size()))));
    }
    return text;
}

wifi::Problem noPhoneAddress() {
    return makeProblem(
        wifi::Failure::NoPhoneAddress,
        QObject::tr("The Wi-Fi address of the phone could not be read."),
        QObject::tr("The phone is not connected to Wi-Fi, or it does not show its address to adb."),
        QObject::tr("Connect the phone to Wi-Fi, or type its IP address (Settings > About phone > "
                    "Status information)."));
}

wifi::Problem noUsbPhone() {
    return makeProblem(
        wifi::Failure::NoUsbDevice,
        QObject::tr("No phone with a USB connection is selected."),
        QObject::tr("The TCP/IP mode is switched on through a USB cable, and the phone must be "
                    "ready."),
        QObject::tr("Plug in the phone, allow USB debugging and select it on the USB tab."));
}

} // namespace

ConnectionService::ConnectionService(DeviceManager& devices, SettingsStore& store,
                                     QObject* parent)
    : QObject(parent),
      m_devices(devices),
      m_store(store),
      m_qrPollTimer(this),
      m_qrTimeout(this),
      m_verifyTimer(this) {
    qRegisterMetaType<scrism::ConnectionService::Outcome>();

    m_qrPollTimer.setInterval(kQrPollMs);
    connect(&m_qrPollTimer, &QTimer::timeout, this, &ConnectionService::pollQr);
    m_qrTimeout.setSingleShot(true);
    connect(&m_qrTimeout, &QTimer::timeout, this, [this] {
        if (m_task != Task::QrPair || m_qrPairing) {
            return;
        }
        fail(Task::QrPair,
             makeProblem(wifi::Failure::QrTimeout, tr("The QR code was not scanned in time."),
                         tr("No phone announced itself for this code within two minutes."),
                         tr("Open \"Pair device with QR code\" on the phone (the phone and this "
                            "computer must be on the same Wi-Fi) and press New QR code.")));
    });

    m_verifyTimer.setSingleShot(true);
    connect(&m_verifyTimer, &QTimer::timeout, this, [this] { checkVerify(true); });
    // Looked at on the next turn of the event loop, never inside the device manager's own signal.
    connect(&m_devices, &DeviceManager::devicesChanged, this, [this] {
        if (m_verifyActive) {
            QTimer::singleShot(0, this, [this] { checkVerify(false); });
        }
    });
}

ConnectionService::~ConnectionService() = default;

std::optional<wifi::Problem> ConnectionService::blocker() const {
    if (!m_devices.client().available()) {
        return makeProblem(
            wifi::Failure::AdbMissing, tr("adb was not found."),
            tr("There is no adb program next to Scrism and none in PATH."),
            tr("Put adb in the \"tools\" folder next to \"bin\", or choose it under Settings > "
               "ADB."));
    }
    switch (m_devices.serverState()) {
        case DeviceManager::ServerState::Running:
            return std::nullopt;
        case DeviceManager::ServerState::Failed:
            return wifi::Problem{wifi::Failure::ServerNotRunning, m_devices.serverGuidance()};
        case DeviceManager::ServerState::Starting:
            return makeProblem(wifi::Failure::ServerNotRunning,
                               tr("The adb server is still starting."), QString(),
                               tr("Wait a moment and try again."));
        case DeviceManager::ServerState::Stopped:
            break;
    }
    return makeProblem(wifi::Failure::ServerNotRunning, tr("The adb server is not running."),
                       QString(), tr("Press Refresh on the USB tab to start it."));
}

std::optional<wifi::Problem> ConnectionService::pairingBlocker() const {
    const QString version = m_devices.adbVersion();
    if (wifi::adbSupportsPairing(version)) {
        return std::nullopt;
    }
    return wifi::Problem{wifi::Failure::AdbTooOld, wifi::adbTooOldForPairing(version)};
}

Guidance ConnectionService::androidWarning() const {
    if (!m_devices.hasSelection()) {
        return {};
    }
    const AdbDevice d = m_devices.selectedDevice();
    if (d.infoLoaded && d.sdk > 0 && d.sdk < 30) {
        return wifi::wirelessNeedsAndroid11(d.sdk, d.androidRelease);
    }
    return {};
}

wifi::Endpoint ConnectionService::lastEndpoint() const {
    return wifi::parseEndpoint(m_store.lastWifiEndpoint());
}

wifi::Endpoint ConnectionService::reconnectTarget() const {
    if (m_devices.hasSelection()) {
        const AdbDevice d = m_devices.selectedDevice();
        if (d.transport() == TransportType::Network) {
            const wifi::Endpoint e = wifi::parseEndpoint(d.serial);
            if (e.isValid()) {
                return e;
            }
        }
    }
    return lastEndpoint();
}

// ---- task bookkeeping ----

bool ConnectionService::begin(Task task) {
    if (m_task != Task::None) {
        logDebug(kCategory, tr("A Wi-Fi task is already running, the new request was ignored"));
        return false;
    }
    ++m_token;
    m_task = task;
    emit busyChanged();
    return true;
}

void ConnectionService::reject(Task task, const wifi::Problem& problem,
                               const wifi::Endpoint& endpoint) {
    Outcome o;
    o.task = task;
    o.failure = problem.kind;
    o.guidance = problem.guidance;
    o.message = problem.guidance.what;
    o.endpoint = endpoint;
    report(o);
}

void ConnectionService::fail(Task task, const wifi::Problem& problem,
                             const wifi::Endpoint& endpoint) {
    Outcome o;
    o.task = task;
    o.failure = problem.kind;
    o.guidance = problem.guidance;
    o.message = problem.guidance.what;
    o.endpoint = endpoint;
    finish(o);
}

void ConnectionService::finish(const Outcome& outcome) {
    m_verifyActive = false;
    m_verifyTimer.stop();
    stopQrTimers();
    m_task = Task::None;
    emit busyChanged();
    report(outcome);
}

void ConnectionService::report(const Outcome& outcome) {
    if (outcome.ok) {
        logInfo(kCategory, outcome.message);
    } else if (outcome.guidance.cause.isEmpty()) {
        logWarn(kCategory, outcome.message);
    } else {
        logWarn(kCategory, tr("%1 (%2)").arg(outcome.message, outcome.guidance.cause));
    }
    emit finished(outcome);
}

bool ConnectionService::checkAddress(Task task, const QString& host, int port, bool pairing,
                                     wifi::Endpoint* endpoint) {
    wifi::Endpoint e;
    e.host = host.trimmed();
    e.port = port;
    if (!wifi::isValidIpv4(e.host)) {
        reject(task, badAddress(pairing), e);
        return false;
    }
    if (!wifi::isValidPort(e.port)) {
        reject(task, badPort(pairing), e);
        return false;
    }
    *endpoint = e;
    return true;
}

void ConnectionService::rememberEndpoint(const wifi::Endpoint& endpoint) {
    if (!endpoint.isValid() || endpoint.toString() == m_store.lastWifiEndpoint()) {
        return;
    }
    m_store.saveLastWifiEndpoint(endpoint.toString());
    logInfo(kCategory, tr("%1 is remembered for Reconnect").arg(endpoint.toString()));
    emit lastEndpointChanged();
}

// ---- Wireless debugging ----

void ConnectionService::pair(const QString& host, int port, const QString& code) {
    if (busy()) {
        return;
    }
    if (const auto b = blocker()) {
        reject(Task::Pair, *b);
        return;
    }
    if (const auto b = pairingBlocker()) {
        reject(Task::Pair, *b);
        return;
    }
    wifi::Endpoint endpoint;
    if (!checkAddress(Task::Pair, host, port, true, &endpoint)) {
        return;
    }
    const QString pairingCode = code.trimmed();
    if (!wifi::isValidPairingCode(pairingCode)) {
        reject(Task::Pair,
               makeProblem(wifi::Failure::BadCode, tr("The pairing code is not valid."),
                           tr("The code has exactly six digits."),
                           tr("Read the six digits in the pairing dialog of the phone (Developer "
                              "options > Wireless debugging > Pair device with pairing code).")),
               endpoint);
        return;
    }
    if (!begin(Task::Pair)) {
        return;
    }
    logInfo(kCategory, tr("Pairing with %1").arg(endpoint.toString()));
    runPair(Task::Pair, endpoint, pairingCode);
}

// Runs "adb pair" for the task that is running now (Pair, or QrPair once the phone was found).
void ConnectionService::runPair(Task task, const wifi::Endpoint& endpoint, const QString& code) {
    const int token = m_token;
    m_devices.client().run(
        {QStringLiteral("pair"), endpoint.toString(), code}, kPairTimeoutMs, this,
        [this, token, task, endpoint](const AdbResult& r) {
            if (!current(token)) {
                return;
            }
            if (!r.started) {
                fail(task, notStarted(r), endpoint);
                return;
            }
            const QString text = allText(r);
            if (!r.timedOut && wifi::parsePairReply(text).ok) {
                Outcome o;
                o.task = task;
                o.ok = true;
                o.endpoint = endpoint;
                o.message = tr("Paired with %1").arg(endpoint.host);
                if (task == Task::QrPair) {
                    finishQrPairing(token, o);
                    return;
                }
                finish(o);
                return;
            }
            fail(task, wifi::explainPairFailure(text, r.timedOut), endpoint);
        },
        tr("pair %1 ******").arg(endpoint.toString()));
}

void ConnectionService::connectTo(const QString& host, int port) {
    if (busy()) {
        return;
    }
    if (const auto b = blocker()) {
        reject(Task::Connect, *b);
        return;
    }
    wifi::Endpoint endpoint;
    if (!checkAddress(Task::Connect, host, port, false, &endpoint)) {
        return;
    }
    if (!begin(Task::Connect)) {
        return;
    }
    logInfo(kCategory, tr("Connecting to %1").arg(endpoint.toString()));
    runConnect(endpoint, Task::Connect, 1);
}

void ConnectionService::reconnect() {
    if (busy()) {
        return;
    }
    const wifi::Endpoint target = reconnectTarget();
    if (!target.isValid()) {
        reject(Task::Connect,
               makeProblem(wifi::Failure::Generic, tr("There is nothing to reconnect to."),
                           tr("No Wi-Fi connection has worked yet."),
                           tr("Connect with the IP address and port of the phone first.")));
        return;
    }
    connectTo(target.host, target.port);
}

void ConnectionService::runConnect(const wifi::Endpoint& endpoint, Task task, int attemptsLeft) {
    const int token = m_token;
    m_devices.client().run(
        {QStringLiteral("connect"), endpoint.toString()}, kConnectTimeoutMs, this,
        [this, token, endpoint, task, attemptsLeft](const AdbResult& r) {
            if (!current(token)) {
                return;
            }
            if (!r.started) {
                fail(task, notStarted(r), endpoint);
                return;
            }
            const QString text = allText(r);
            const wifi::ConnectReply reply = wifi::parseConnectReply(text);
            if (!r.timedOut && reply.ok) {
                startVerify(endpoint, task, reply.already);
                return;
            }
            if (attemptsLeft > 1) {
                logInfo(kCategory,
                        tr("%1 does not answer yet, trying again").arg(endpoint.toString()));
                QTimer::singleShot(kRetryDelayMs, this,
                                   [this, token, endpoint, task, attemptsLeft] {
                                       if (current(token)) {
                                           runConnect(endpoint, task, attemptsLeft - 1);
                                       }
                                   });
                return;
            }
            fail(task, wifi::explainConnectFailure(text, r.timedOut, endpoint), endpoint);
        });
}

// adb says "connected" as soon as the TCP connection stands. Whether the phone is usable
// is only known once it shows up in the device list as ready.
void ConnectionService::startVerify(const wifi::Endpoint& endpoint, Task task, bool already) {
    m_verifyEndpoint = endpoint;
    m_verifyTask = task;
    m_verifyAlready = already;
    m_verifyActive = true;
    m_verifyTimer.start(kVerifyTimeoutMs);
    checkVerify(false);
}

void ConnectionService::checkVerify(bool final) {
    if (!m_verifyActive) {
        return;
    }
    const QString serial = m_verifyEndpoint.toString();
    const AdbDevice* d = m_devices.find(serial);

    if (d && d->state == DeviceState::Online) {
        connected(serial, true);
        return;
    }
    if (d && d->state == DeviceState::Unauthorized) {
        // The address is right; the phone only waits for the user. It connects by itself
        // once the prompt was accepted, so the address is kept for Reconnect.
        rememberEndpoint(m_verifyEndpoint);
        fail(m_verifyTask,
             makeProblem(wifi::Failure::DeviceUnauthorized,
                         tr("The phone has not allowed this computer yet."),
                         tr("The \"Allow debugging\" prompt is waiting on the phone, or it was "
                            "denied."),
                         tr("Unlock the phone and tap Allow (tick \"Always allow\"). The phone "
                            "connects by itself afterwards; press Reconnect if it does not.")),
             m_verifyEndpoint);
        return;
    }
    if (!final) {
        return; // still negotiating
    }

    if (!d && m_verifyAlready) {
        // adb may know this phone under its mDNS name instead of ip:port. It said that the
        // address is already connected, so a ready Wi-Fi device is that phone.
        QString other;
        int count = 0;
        for (const AdbDevice& candidate : m_devices.devices()) {
            if (candidate.transport() == TransportType::Network && candidate.isOnline()) {
                if (other.isEmpty()) {
                    other = candidate.serial;
                }
                ++count;
            }
        }
        if (count > 0) {
            logInfo(kCategory, tr("adb lists %1 under the name %2").arg(serial, other));
            connected(other, count == 1);
            return;
        }
    }
    if (d && d->state == DeviceState::Offline) {
        fail(m_verifyTask,
             makeProblem(wifi::Failure::DeviceOffline,
                         tr("The phone is connected but does not answer."),
                         tr("It is asleep, or its Wi-Fi dropped the connection."),
                         tr("Wake the phone and press Reconnect.")),
             m_verifyEndpoint);
        return;
    }
    fail(m_verifyTask,
         makeProblem(wifi::Failure::NotListed, tr("The phone is not in the device list."),
                     tr("adb reported a connection, but the phone did not show up. It may have "
                        "dropped the connection again."),
                     tr("Wait a few seconds and press Refresh on the USB tab. If the phone stays "
                        "missing, connect again.")),
         m_verifyEndpoint);
}

void ConnectionService::connected(const QString& serial, bool select) {
    const wifi::Endpoint endpoint = m_verifyEndpoint;
    const Task task = m_verifyTask;
    rememberEndpoint(endpoint);
    if (select) {
        m_devices.select(serial);
    }
    Outcome o;
    o.task = task;
    o.ok = true;
    o.endpoint = endpoint;
    o.serial = serial;
    const AdbDevice* d = m_devices.find(serial);
    const QString name = d ? d->fullName() : serial;
    o.message = name == serial ? tr("Connected to %1").arg(serial)
                               : tr("Connected to %1 (%2)").arg(name, serial);
    finish(o);
}

// ---- Discovery ----

void ConnectionService::discover() {
    if (busy()) {
        return;
    }
    if (const auto b = blocker()) {
        reject(Task::Discover, *b);
        return;
    }
    if (!begin(Task::Discover)) {
        return;
    }
    logInfo(kCategory, tr("Looking for phones on the network"));
    runDiscover(1);
}

void ConnectionService::runDiscover(int attempt) {
    const int token = m_token;
    m_devices.client().run(
        {QStringLiteral("mdns"), QStringLiteral("services")}, kDiscoverTimeoutMs, this,
        [this, token, attempt](const AdbResult& r) {
            if (!current(token)) {
                return;
            }
            if (!r.started) {
                fail(Task::Discover, notStarted(r));
                return;
            }
            const QString text = allText(r);
            if (r.timedOut || !r.ok() || wifi::mdnsUnavailable(text)) {
                const QString detail = r.timedOut ? tr("adb did not answer in time.")
                                                  : r.failureText();
                fail(Task::Discover,
                     makeProblem(wifi::Failure::MdnsUnavailable,
                                 tr("This adb cannot search the network for phones."), detail,
                                 tr("Type the IP address and port by hand: the phone shows them "
                                    "on its Wireless debugging screen.")));
                return;
            }
            const QList<wifi::Service> found = wifi::parseMdnsServices(text);
            if (found.isEmpty() && attempt < kDiscoverAttempts) {
                QTimer::singleShot(kDiscoverRetryDelayMs, this, [this, token, attempt] {
                    if (current(token)) {
                        runDiscover(attempt + 1);
                    }
                });
                return;
            }
            m_services = found;
            emit servicesChanged();
            if (found.isEmpty()) {
                fail(Task::Discover,
                     makeProblem(wifi::Failure::NothingFound,
                                 tr("No phone was found on the network."),
                                 tr("Wireless debugging is off, the phone is on another network, "
                                    "or the pairing dialog is closed (it is only announced while "
                                    "it is open)."),
                                 tr("Turn on Wireless debugging, open \"Pair device with pairing "
                                    "code\" if you want to pair, and press Scan network again.")));
                return;
            }
            Outcome o;
            o.task = Task::Discover;
            o.ok = true;
            o.message = tr("%n service(s) found on the network", nullptr,
                           static_cast<int>(found.size()));
            finish(o);
        });
}

// ---- Pairing with a QR code ----

QString ConnectionService::qrPayload() const {
    if (m_task != Task::QrPair || m_qrName.isEmpty()) {
        return {};
    }
    return wifi::qrPairingPayload(m_qrName, m_qrPassword);
}

void ConnectionService::startQrPairing() {
    if (busy()) {
        return;
    }
    if (const auto b = blocker()) {
        reject(Task::QrPair, *b);
        return;
    }
    if (const auto b = pairingBlocker()) {
        reject(Task::QrPair, *b);
        return;
    }
    if (!begin(Task::QrPair)) {
        return;
    }
    // A new name and password for every code: an old code on a screenshot is worth nothing.
    m_qrName = QStringLiteral("scrism-") + randomText(kQrNameLength);
    m_qrPassword = randomText(kQrPasswordLength);
    m_qrQueryRunning = false;
    m_qrPairing = false;
    logInfo(kCategory, tr("Waiting for the phone to scan the QR code"));
    m_qrPollTimer.start();
    m_qrTimeout.start(kQrTimeoutMs);
    emit qrPairingStarted(qrPayload());
    pollQr();
}

void ConnectionService::cancelQrPairing() {
    if (m_task != Task::QrPair || m_qrPairing) {
        return;
    }
    ++m_token; // a late reply of the running query is ignored
    stopQrTimers();
    m_task = Task::None;
    logInfo(kCategory, tr("QR pairing was cancelled"));
    emit busyChanged();
}

void ConnectionService::stopQrTimers() {
    m_qrPollTimer.stop();
    m_qrTimeout.stop();
    m_qrQueryRunning = false;
    m_qrPairing = false;
    m_qrName.clear();
    m_qrPassword.clear();
}

// One look at the services on the network. The phone announces a pairing service named like
// the QR code as soon as it has scanned it.
void ConnectionService::pollQr() {
    if (m_task != Task::QrPair || m_qrQueryRunning || m_qrPairing) {
        return;
    }
    m_qrQueryRunning = true;
    const int token = m_token;
    m_devices.client().run(
        {QStringLiteral("mdns"), QStringLiteral("services")}, kDiscoverTimeoutMs, this,
        [this, token](const AdbResult& r) {
            if (!current(token)) {
                return;
            }
            m_qrQueryRunning = false;
            if (!r.started) {
                fail(Task::QrPair, notStarted(r));
                return;
            }
            if (r.timedOut) {
                return; // the next tick asks again
            }
            const QString text = allText(r);
            if (!r.ok() || wifi::mdnsUnavailable(text)) {
                fail(Task::QrPair,
                     makeProblem(wifi::Failure::MdnsUnavailable,
                                 tr("This adb cannot search the network for phones."),
                                 r.failureText(),
                                 tr("Pair with the six-digit pairing code instead: the phone "
                                    "shows the address, port and code in its pairing dialog.")));
                return;
            }
            for (const wifi::Service& s : wifi::parseMdnsServices(text)) {
                if (s.kind != wifi::Service::Kind::Pairing || s.name != m_qrName) {
                    continue;
                }
                m_qrPairing = true;
                m_qrPollTimer.stop();
                m_qrTimeout.stop();
                logInfo(kCategory, tr("The phone scanned the QR code, pairing with %1")
                                       .arg(s.endpoint.toString()));
                emit qrPhoneFound(s.endpoint.host);
                runPair(Task::QrPair, s.endpoint, m_qrPassword);
                return;
            }
        });
}

// Paired by QR: the phone announces its connection port a moment later. Look it up once so
// the page can fill in the Connect fields, then report.
void ConnectionService::finishQrPairing(int token, const Outcome& outcome) {
    QTimer::singleShot(kAfterPairDelayMs, this, [this, token, outcome] {
        if (!current(token)) {
            return;
        }
        m_devices.client().run(
            {QStringLiteral("mdns"), QStringLiteral("services")}, kDiscoverTimeoutMs, this,
            [this, token, outcome](const AdbResult& r) {
                if (!current(token)) {
                    return;
                }
                if (r.ok() && !wifi::mdnsUnavailable(allText(r))) {
                    const QList<wifi::Service> found = wifi::parseMdnsServices(allText(r));
                    if (!found.isEmpty()) {
                        m_services = found;
                        emit servicesChanged();
                    }
                }
                finish(outcome);
            });
    });
}

// ---- Classic TCP/IP ----

void ConnectionService::queryAddress(const QString& usbSerial, const AddressCallback& done) {
    const int token = m_token;
    m_devices.client().run(
        {QStringLiteral("-s"), usbSerial, QStringLiteral("shell"), QStringLiteral("ip"),
         QStringLiteral("-f"), QStringLiteral("inet"), QStringLiteral("addr"),
         QStringLiteral("show")},
        kAddressTimeoutMs, this, [this, token, done](const AdbResult& r) {
            if (!current(token)) {
                return;
            }
            done(r.ok() ? wifi::parsePhoneAddress(r.out) : QString());
        });
}

void ConnectionService::detectAddress(const QString& usbSerial) {
    if (busy()) {
        return;
    }
    if (const auto b = blocker()) {
        reject(Task::DetectAddress, *b);
        return;
    }
    const AdbDevice* d = m_devices.find(usbSerial);
    if (!d || !d->isOnline() || d->transport() == TransportType::Network) {
        reject(Task::DetectAddress, noUsbPhone());
        return;
    }
    if (!begin(Task::DetectAddress)) {
        return;
    }
    queryAddress(usbSerial, [this](const QString& host) {
        if (host.isEmpty()) {
            fail(Task::DetectAddress, noPhoneAddress());
            return;
        }
        emit addressDetected(host);
        Outcome o;
        o.task = Task::DetectAddress;
        o.ok = true;
        o.endpoint.host = host;
        o.message = tr("The Wi-Fi address of the phone is %1").arg(host);
        finish(o);
    });
}

void ConnectionService::enableTcpip(const QString& usbSerial, const QString& host, int port) {
    if (busy()) {
        return;
    }
    if (const auto b = blocker()) {
        reject(Task::Tcpip, *b);
        return;
    }
    const AdbDevice* d = m_devices.find(usbSerial);
    if (!d || !d->isOnline() || d->transport() == TransportType::Network) {
        reject(Task::Tcpip, noUsbPhone());
        return;
    }
    const QString hostText = host.trimmed();
    wifi::Endpoint endpoint;
    endpoint.port = port;
    if (!hostText.isEmpty()) {
        if (!checkAddress(Task::Tcpip, hostText, port, false, &endpoint)) {
            return;
        }
    } else if (!wifi::isValidPort(port)) {
        // The address is read from the phone below; only the port is known now.
        reject(Task::Tcpip, badPort(false), endpoint);
        return;
    }
    if (!begin(Task::Tcpip)) {
        return;
    }
    if (!hostText.isEmpty()) {
        startTcpip(usbSerial, endpoint);
        return;
    }
    queryAddress(usbSerial, [this, usbSerial, port](const QString& found) {
        if (found.isEmpty()) {
            fail(Task::Tcpip, noPhoneAddress());
            return;
        }
        wifi::Endpoint e;
        e.host = found;
        e.port = port;
        emit addressDetected(found);
        startTcpip(usbSerial, e);
    });
}

void ConnectionService::startTcpip(const QString& usbSerial, const wifi::Endpoint& endpoint) {
    const int token = m_token;
    logInfo(kCategory, tr("Switching %1 to TCP/IP mode on port %2")
                           .arg(usbSerial)
                           .arg(endpoint.port));
    m_devices.client().run(
        {QStringLiteral("-s"), usbSerial, QStringLiteral("tcpip"),
         QString::number(endpoint.port)},
        kTcpipTimeoutMs, this, [this, token, endpoint](const AdbResult& r) {
            if (!current(token)) {
                return;
            }
            if (!r.started) {
                fail(Task::Tcpip, notStarted(r), endpoint);
                return;
            }
            const QString text = allText(r);
            if (r.timedOut || !wifi::tcpipSucceeded(text)) {
                fail(Task::Tcpip, wifi::explainTcpipFailure(text, r.timedOut), endpoint);
                return;
            }
            QTimer::singleShot(kTcpipRestartDelayMs, this, [this, token, endpoint] {
                if (current(token)) {
                    runConnect(endpoint, Task::Tcpip, kTcpipConnectAttempts);
                }
            });
        });
}

} // namespace scrism
