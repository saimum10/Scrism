#include "adb/WifiParser.h"

#include <QtTest>

using namespace scrism;
using namespace scrism::wifi;

class TestWifiParser : public QObject {
    Q_OBJECT
private slots:
    void ipv4Validation_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("valid");
        QTest::newRow("normal") << "192.168.0.10" << true;
        QTest::newRow("zero octet") << "10.0.0.0" << true;
        QTest::newRow("three octets") << "192.168.0" << false;
        QTest::newRow("too big") << "192.168.0.256" << false;
        QTest::newRow("leading zero (octal in inet_aton)") << "192.168.0.010" << false;
        QTest::newRow("all zero") << "0.0.0.0" << false;
        QTest::newRow("option lookalike") << "-a.b.c.d" << false;
        QTest::newRow("trailing blank") << "192.168.0.1 " << false;
        QTest::newRow("empty part") << "192..0.1" << false;
        QTest::newRow("empty") << "" << false;
    }
    void ipv4Validation() {
        QFETCH(QString, text);
        QFETCH(bool, valid);
        QCOMPARE(isValidIpv4(text), valid);
    }

    void qrPayloadHasTheFormatOfTheAndroidScanner() {
        QCOMPARE(qrPairingPayload("scrism-AbCd234567", "xY7mK2pQ9nRt"),
                 QString("WIFI:T:ADB;S:scrism-AbCd234567;P:xY7mK2pQ9nRt;;"));
    }

    void portsAndCodes() {
        QVERIFY(isValidPort(1));
        QVERIFY(isValidPort(65535));
        QVERIFY(!isValidPort(0));
        QVERIFY(!isValidPort(65536));
        QVERIFY(isValidPairingCode("123456"));
        QVERIFY(isValidPairingCode("000000"));
        QVERIFY(!isValidPairingCode("12345"));
        QVERIFY(!isValidPairingCode("1234567"));
        QVERIFY(!isValidPairingCode("12a456"));
        QVERIFY(!isValidPairingCode(""));
    }

    void endpoints() {
        const Endpoint e = parseEndpoint(" 192.168.0.23:5555\n");
        QVERIFY(e.isValid());
        QCOMPARE(e.host, QString("192.168.0.23"));
        QCOMPARE(e.port, 5555);
        QCOMPARE(e.toString(), QString("192.168.0.23:5555"));
        for (const char* bad : {"192.168.0.23", "192.168.0.23:0", "192.168.0.23:99999",
                                "192.168.0.23:12ab", "[fe80::1]:5555", "C123", ""}) {
            QVERIFY2(!parseEndpoint(bad).isValid(), bad);
        }
        QVERIFY(!parseEndpoint("adb-X-Y._adb-tls-connect._tcp").isValid());
        QVERIFY(Endpoint{}.toString().isEmpty());
    }

    void pairReply() {
        const PairReply ok =
            parsePairReply("Successfully paired to 192.168.0.5:37000 [guid=adb-R58M-AbCdEf]\n");
        QVERIFY(ok.ok);
        QCOMPARE(ok.guid, QString("adb-R58M-AbCdEf"));
        QVERIFY(parsePairReply("Successfully paired to 192.168.0.5:37000").ok);
        QVERIFY(!parsePairReply("Failed: Wrong password or connection was dropped.").ok);
        QVERIFY(!parsePairReply("").ok);
    }

    void connectReply() {
        QVERIFY(parseConnectReply("connected to 192.168.0.5:5555\n").ok);
        const ConnectReply again =
            parseConnectReply("* daemon started successfully\nalready connected to 1.2.3.4:5555\n");
        QVERIFY(again.ok);
        QVERIFY(again.already);
        QVERIFY(!parseConnectReply("failed to connect to '1.2.3.4:5555': Connection refused").ok);
        QVERIFY(!parseConnectReply("cannot connect to 1.2.3.4:5555: Connection refused (111)").ok);
        QVERIFY(!parseConnectReply("failed to authenticate to 1.2.3.4:41123").ok);
        QVERIFY(!parseConnectReply("").ok);
    }

    void connectFailuresAreTold_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("timedOut");
        QTest::addColumn<int>("kind");
        QTest::newRow("not paired") << "failed to authenticate to 1.2.3.4:41123" << false
                                    << int(Failure::NotPaired);
        QTest::newRow("refused") << "failed to connect to '1.2.3.4:41123': Connection refused"
                                 << false << int(Failure::Refused);
        QTest::newRow("refused, old text")
            << "cannot connect to 1.2.3.4:5555: Connection refused (111)" << false
            << int(Failure::Refused);
        QTest::newRow("timed out") << "failed to connect to '1.2.3.4:41123': Connection timed out"
                                   << false << int(Failure::Unreachable);
        QTest::newRow("no route") << "failed to connect: No route to host" << false
                                  << int(Failure::Unreachable);
        QTest::newRow("adb timed out") << "" << true << int(Failure::Unreachable);
        QTest::newRow("something else") << "error: something odd" << false
                                        << int(Failure::ConnectFailed);
    }
    void connectFailuresAreTold() {
        QFETCH(QString, text);
        QFETCH(bool, timedOut);
        QFETCH(int, kind);
        Endpoint ep;
        ep.host = "1.2.3.4";
        ep.port = 41123;
        const Problem p = explainConnectFailure(text, timedOut, ep);
        QCOMPARE(int(p.kind), kind);
        // Every explanation says what happened, the likely cause and what to do.
        QVERIFY(!p.guidance.what.isEmpty());
        QVERIFY(!p.guidance.cause.isEmpty());
        QVERIFY(!p.guidance.action.isEmpty());
    }

    void unknownConnectFailureQuotesAdb() {
        Endpoint ep;
        ep.host = "1.2.3.4";
        ep.port = 41123;
        const Problem p = explainConnectFailure("error: something odd", false, ep);
        QVERIFY(p.guidance.cause.contains("something odd"));
        QVERIFY(p.guidance.what.contains("1.2.3.4:41123"));
    }

    void pairFailuresAreTold() {
        QCOMPARE(int(explainPairFailure("Failed: Wrong password or connection was dropped.", false).kind),
                 int(Failure::PairWrongCode));
        QCOMPARE(int(explainPairFailure("Failed: Unable to start pairing client.", false).kind),
                 int(Failure::PairUnreachable));
        QCOMPARE(int(explainPairFailure("", true).kind), int(Failure::PairUnreachable));
        const Problem other = explainPairFailure("error: protocol fault (couldn't read status)", false);
        QCOMPARE(int(other.kind), int(Failure::PairFailed));
        QVERIFY(other.guidance.cause.contains("protocol fault"));
    }

    void tcpip() {
        QVERIFY(tcpipSucceeded("restarting in TCP mode port: 5555\n"));
        QVERIFY(!tcpipSucceeded("error: closed"));
        const Problem p = explainTcpipFailure("error: device offline", false);
        QCOMPARE(int(p.kind), int(Failure::TcpipFailed));
        QVERIFY(p.guidance.cause.contains("device offline"));
    }

    void mdnsServices() {
        const QString text =
            "List of discovered mdns services\n"
            "adb-R58M123ABC-AbCdEf\t_adb-tls-connect._tcp.\t192.168.0.5:41123\n"
            "adb-R58M123ABC-AbCdEf\t_adb-tls-pairing._tcp\t192.168.0.5:37000\n"
            "adb-R58M123ABC-AbCdEf\t_adb-tls-connect._tcp\t192.168.0.5:41123\n"
            "adb-IPV6\t_adb-tls-connect._tcp\tfe80::1:41123\n"
            "old-phone\t_adb._tcp\t192.168.0.9:5555\n";
        const QList<Service> services = parseMdnsServices(text);
        QCOMPARE(services.size(), 3); // the repeated and the IPv6 entry are left out
        QCOMPARE(int(services[0].kind), int(Service::Kind::Connect));
        QCOMPARE(services[0].endpoint.port, 41123);
        QCOMPARE(services[0].name, QString("adb-R58M123ABC-AbCdEf"));
        QCOMPARE(int(services[1].kind), int(Service::Kind::Pairing));
        QCOMPARE(services[1].endpoint.port, 37000);
        QCOMPARE(int(services[2].kind), int(Service::Kind::Legacy));
        QCOMPARE(services[2].endpoint.host, QString("192.168.0.9"));
        QVERIFY(parseMdnsServices("List of discovered mdns services\n").isEmpty());
    }

    void mdnsAvailability() {
        QVERIFY(mdnsUnavailable("ERROR: mdns discovery unavailable"));
        QVERIFY(!mdnsUnavailable("List of discovered mdns services\n"));
    }

    void phoneAddress() {
        const QString longFormat =
            "1: lo: <LOOPBACK,UP,LOWER_UP> mtu 65536 qdisc noqueue state UNKNOWN\n"
            "    inet 127.0.0.1/8 scope host lo\n"
            "       valid_lft forever preferred_lft forever\n"
            "5: rmnet_data1: <UP> mtu 1500\n"
            "    inet 10.20.30.40/30 scope global rmnet_data1\n"
            "22: wlan0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc mq state UP\n"
            "    inet 192.168.0.23/24 brd 192.168.0.255 scope global wlan0\n";
        QCOMPARE(parsePhoneAddress(longFormat), QString("192.168.0.23"));

        const QString oneLine =
            "1: lo    inet 127.0.0.1/8 scope host lo\\       valid_lft forever\n"
            "7: rndis0    inet 192.168.42.129/24 brd 192.168.42.255 scope global rndis0\\  x\n"
            "22: wlan0    inet 10.1.2.3/24 brd 10.1.2.255 scope global wlan0\\       x\n";
        QCOMPARE(parsePhoneAddress(oneLine), QString("10.1.2.3")); // not the USB tethering address

        const QString hotspot =
            "3: ap0: <UP> mtu 1500\n    inet 192.168.43.1/24 scope global ap0\n"
            "9: eth0: <UP> mtu 1500\n    inet 172.16.0.8/24 scope global eth0\n";
        QCOMPARE(parsePhoneAddress(hotspot), QString("192.168.43.1"));

        QVERIFY(parsePhoneAddress("5: rmnet_data1: <UP>\n    inet 10.20.30.40/30 scope global x\n")
                    .isEmpty());
        QVERIFY(parsePhoneAddress("").isEmpty());
    }

    void adbVersion() {
        QCOMPARE(adbBuildMajor("1.0.41 (34.0.5-10900879)"), 34);
        QCOMPARE(adbBuildMajor("34.0.5-fake"), 34);
        QCOMPARE(adbBuildMajor("1.0.41"), -1);
        QCOMPARE(adbBuildMajor(""), -1);
        QVERIFY(adbSupportsPairing("1.0.41 (34.0.5-fake)"));
        QVERIFY(adbSupportsPairing("1.0.41")); // unknown is not blocked
        QVERIFY(!adbSupportsPairing("1.0.39 (29.0.6-6198805)"));
        QVERIFY(!adbTooOldForPairing("1.0.39 (29.0.6-6198805)").isEmpty());
        QVERIFY(!wirelessNeedsAndroid11(29, "10").isEmpty());
    }
};

QTEST_MAIN(TestWifiParser)
#include "tst_wifiparser.moc"
