#pragma once

#include "DeviceInfo.h"

#include <QList>
#include <QString>

namespace scrism::wifi {

// An IPv4 address and a port. Only dotted IPv4 addresses are accepted: that is
// what a phone on a home network has, and it keeps text that adb could read as an
// option (a name starting with "-") out of its argument list.
struct Endpoint {
    QString host;
    int port = 0;

    bool isValid() const;
    QString toString() const; // "192.168.0.10:5555", empty when invalid

    bool operator==(const Endpoint&) const = default;
};

// Four decimal numbers 0..255 without leading zeros (inet_aton would read "010"
// as octal), and not 0.0.0.0.
bool isValidIpv4(const QString& host);
bool isValidPort(int port);
// The pairing code of the phone: exactly six digits.
bool isValidPairingCode(const QString& code);
// "192.168.0.10:5555" -> Endpoint. An invalid Endpoint when the text is anything else.
Endpoint parseEndpoint(const QString& text);

// Why a Wi-Fi task did not work. Each has its own three-line explanation.
enum class Failure {
    None,
    // Found before adb is started
    AdbMissing,
    ServerNotRunning,
    BadAddress,
    BadPort,
    BadCode,
    NoUsbDevice,
    AdbTooOld,
    // adb pair
    PairWrongCode,
    PairUnreachable,
    PairFailed,
    // adb connect
    NotPaired,
    Refused,
    Unreachable,
    ConnectFailed,
    // After adb said "connected"
    DeviceUnauthorized,
    DeviceOffline,
    NotListed,
    // Discovery
    MdnsUnavailable,
    NothingFound,
    // Pairing with a QR code
    QrTimeout,
    // TCP/IP workflow
    NoPhoneAddress,
    TcpipFailed,
    // Anything else
    Generic,
};

struct Problem {
    Failure kind = Failure::Generic;
    Guidance guidance;
};

// The text of the QR code that the phone scans under "Pair device with QR code":
// WIFI:T:ADB;S:<service name>;P:<password>;;  The phone then announces a pairing service
// with that name on the network, and the password is the pairing code for "adb pair".
// name and password must not contain a backslash, ; , : or quotes (the generator uses letters and
// digits only).
QString qrPairingPayload(const QString& name, const QString& password);

// Result of "adb pair": adb prints "Successfully paired to <host:port> [guid=...]"
// and exits with 0 even when pairing failed, so only the text counts.
struct PairReply {
    bool ok = false;
    QString guid;
};
PairReply parsePairReply(const QString& text);

// Result of "adb connect": "connected to <host:port>" or "already connected to
// <host:port>". Failures are printed with exit code 0 by older adb versions, so
// the text decides here as well.
struct ConnectReply {
    bool ok = false;
    bool already = false;
};
ConnectReply parseConnectReply(const QString& text);

// Explanations. text is everything adb printed (stdout and stderr), timedOut says
// that adb did not answer in time.
Problem explainPairFailure(const QString& text, bool timedOut);
Problem explainConnectFailure(const QString& text, bool timedOut, const Endpoint& endpoint);
Problem explainTcpipFailure(const QString& text, bool timedOut);

// "adb tcpip <port>" answers "restarting in TCP mode port: <port>".
bool tcpipSucceeded(const QString& text);

// A service that "adb mdns services" lists.
struct Service {
    enum class Kind { Pairing, Connect, Legacy };

    Kind kind = Kind::Connect;
    QString name; // the mDNS instance name, e.g. adb-R58M123ABC-AbCdEf
    Endpoint endpoint;

    bool operator==(const Service&) const = default;
};

// Parses "adb mdns services". Lines: <name> <type> <ip:port>, where the type is
// _adb-tls-pairing._tcp, _adb-tls-connect._tcp or _adb._tcp. Services without an
// IPv4 address and repeated services are left out.
QList<Service> parseMdnsServices(const QString& text);
// True when adb says that it has no mDNS support (no backend, daemon missing).
bool mdnsUnavailable(const QString& text);

// Reads the phone's Wi-Fi address from the output of "ip -f inet addr show" (both
// the long format and the one-line "-o" format). Wi-Fi interfaces win over a
// hotspot, which wins over Ethernet; mobile data, USB tethering and VPN
// interfaces are ignored. Empty when there is none.
QString parsePhoneAddress(const QString& ipOutput);

// Major number of the platform-tools build in the text of DeviceManager::adbVersion()
// ("1.0.41 (34.0.5-10900879)" -> 34), or -1 when it is not known.
int adbBuildMajor(const QString& versionText);
// adb pair exists from platform-tools 30. An unknown version is not blocked.
bool adbSupportsPairing(const QString& versionText);

// Shown when the selected phone is known to run Android 10 or older.
Guidance wirelessNeedsAndroid11(int sdk, const QString& release);
Guidance adbTooOldForPairing(const QString& versionText);

} // namespace scrism::wifi
