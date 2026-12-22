#include "../src/core/Util.hpp"
#include "../src/network/AvahiSmbBrowser.hpp"
#include "../src/network/NetworkKeyring.hpp"
#include "../src/network/NetworkService.hpp"
#include "../src/network/ShareService.hpp"
#include "../src/network/SmbDiscovery.hpp"

#include "qelapsedtimer.h"
#include "qeventloop.h"
#include "qhostaddress.h"
#include "qtcpsocket.h"
#include "qtemporarydir.h"
#include "qtest.h"
#include "qurl.h"

#include <map>
#include <string>
#include <vector>

using namespace loaf;

namespace {

    SNetworkProfile sampleSmbProfile() {
        return SNetworkProfile{
            .id       = "one",
            .protocol = ENetworkProtocol::Smb,
            .name     = "Media",
            .server   = "nas.local",
            .share    = "media/movies",
            .username = "alice",
            .domain   = "WORKGROUP",
            .port     = std::nullopt,
            .ssl      = false,
            .remember = false,
        };
    }

} // namespace

class CNetworkServiceTest : public QObject {
    Q_OBJECT
  private Q_SLOTS:
    // smb.rs (13 tests)
    void buildsUris();
    void buildsKeyringAttributes();
    void readsMountEntries();
    void splitsServerPorts();
    void labelsFallBackToServerAndShare();
    void readsAvahiRecords();
    void readsNmblookupHostsAndMergesByAddress();
    void mergesMdnsNamesWithNetbiosAddresses();
    void readsGioNetworkServers();
    void readsSmbclientShareList();
    void readsWsDiscoveryResponses();
    void extractsHostsFromUrls();
    void ignoresUnrelatedTagsWithSamePrefix();

    // network.rs (8 tests)
    void remotePathUsesMostSpecificMount();
    void remotePathUnescapesMountPoint();
    void smbSpaceMetricsReportUsedAndAvailableBytes();
    void smbUriBuilding();
    void webdavUriBuilding();
    void parseMountEntries();
    void parsesKernelCifsMountsAndUsage();
    void friendlyGvfsMountNameExtractsShareOrServer();

    // WP-02 security tests
    void buildUriBracketsIpv6AndSanitizesHost();
    void shareServiceAuthSanitizationStreamingAndRateLimit();

    // Passwordless / guest SMB & GVfs matching
    void matchesGioPromptsAuthErrorsAndGuestProfile();
    void findsPercentEncodedGvfsMountsAndUnmountTarget();
    void avahiBrowserAndKeyringFailGracefullyWithoutDaemon();

    // SFTP, FTP/FTPS, and Rclone support
    void buildsSftpFtpAndRcloneUrisAndMetadata();
    void parsesSftpAndFtpMountEntries();
    void matchesSftpHostKeyAndPassphrasePrompts();
    void buildsKeyringAttributesForSftpFtpAndSkipsRclone();
};

void CNetworkServiceTest::buildsUris() {
    const auto p = sampleSmbProfile();
    QCOMPARE(CNetworkService::buildUri(p), std::string("smb://WORKGROUP;alice@nas.local/media/movies"));

    auto guest = p;
    guest.username.clear();
    guest.domain.clear();
    guest.share.clear();
    QCOMPARE(CNetworkService::buildUri(guest), std::string("smb://nas.local/"));

    auto plain = p;
    plain.domain.clear();
    QCOMPARE(CNetworkService::buildUri(plain), std::string("smb://alice@nas.local/media/movies"));

    auto spaced  = p;
    spaced.share = "my media";
    QCOMPARE(CNetworkService::buildUri(spaced), std::string("smb://WORKGROUP;alice@nas.local/my%20media"));
}

void CNetworkServiceTest::buildsKeyringAttributes() {
    const std::vector<std::string> expected{
        "xdg:schema", std::string(CNetworkKeyring::kGvfsSchema), "server", "nas.local", "protocol", "smb", "user", "alice", "domain", "WORKGROUP",
    };
    QCOMPARE(CNetworkKeyring::keyringAttributes(sampleSmbProfile()), expected);
}

void CNetworkServiceTest::readsMountEntries() {
    const auto entry = CNetworkService::parseSmbMountEntry("smb-share:server=nas.local,share=media,user=alice");
    QVERIFY(entry.has_value());
    QCOMPARE(entry->server, std::string("nas.local"));
    QCOMPARE(entry->share, std::string("media"));
    QCOMPARE(entry->user, std::string("alice"));
    QCOMPARE(entry->domain, std::string());
    QVERIFY(!entry->port.has_value());
    QVERIFY(!CNetworkService::parseSmbMountEntry("smb-share:share=media").has_value());

    const auto withPort = CNetworkService::parseSmbMountEntry("smb-share:domain=WORKGROUP,port=4455,server=127.0.0.1,share=media,user=archy");
    QVERIFY(withPort.has_value());
    QCOMPARE(withPort->port, std::optional<std::uint16_t>(4455));
}

void CNetworkServiceTest::splitsServerPorts() {
    QCOMPARE(CNetworkService::splitServer("nas.local"), (std::pair<std::string_view, std::optional<std::uint16_t>>{"nas.local", std::nullopt}));
    QCOMPARE(CNetworkService::splitServer("127.0.0.1:4455"), (std::pair<std::string_view, std::optional<std::uint16_t>>{"127.0.0.1", std::uint16_t{4455}}));
    QCOMPARE(CNetworkService::splitServer("[fe80::1]:4455"), (std::pair<std::string_view, std::optional<std::uint16_t>>{"fe80::1", std::uint16_t{4455}}));
    QCOMPARE(CNetworkService::splitServer("fe80::1"), (std::pair<std::string_view, std::optional<std::uint16_t>>{"fe80::1", std::nullopt}));
}

void CNetworkServiceTest::labelsFallBackToServerAndShare() {
    auto p = sampleSmbProfile();
    p.name.clear();
    QCOMPARE(p.label(), std::string("nas.local/media/movies"));
    p.share.clear();
    QCOMPARE(p.label(), std::string("nas.local"));
}

void CNetworkServiceTest::readsAvahiRecords() {
    std::map<std::string, SDiscoveredServer> found;
    CSmbDiscovery::addAvahiRecord("NAS", "_smb._tcp", "nas.local.", "192.168.1.5", found);
    CSmbDiscovery::addAvahiRecord("NAS", "_smb._tcp", "nas.local", "fe80::1", found);
    CSmbDiscovery::addAvahiRecord("Printer", "_ipp._tcp", "printer.local", "192.168.1.9", found);
    QCOMPARE(found.size(), std::size_t{1});
    const auto& first = found.begin()->second;
    QCOMPARE(first.server, std::string("nas.local"));
    QCOMPARE(first.name, std::string("NAS"));
    QCOMPARE(first.address, std::string("192.168.1.5"));
}

void CNetworkServiceTest::readsNmblookupHostsAndMergesByAddress() {
    std::map<std::string, SDiscoveredServer> found;
    CSmbDiscovery::parseNmblookup("querying * on 192.168.1.255\n"
                                  "192.168.1.5 *<00>\n"
                                  "Looking up status of 192.168.1.5\n"
                                  "\tWORKSTATION     <00> -         B <ACTIVE>\n"
                                  "\tGROUP           <20> - <GROUP> B <ACTIVE>\n"
                                  "\tINACTIVE        <20> -         B <PERMANENT>\n"
                                  "\tNAS             <20> -         B <ACTIVE>\n"
                                  "\tNAS-ALIAS       <20> -         B <ACTIVE>\n"
                                  "192.168.1.7 *<00>\n"
                                  "Looking up status of 192.168.1.7\n"
                                  "\tDESKTOP         <20> -         B <ACTIVE>\n"
                                  "192.168.1.8 *<00>\n"
                                  "Looking up status of 192.168.1.8\n"
                                  "No reply from 192.168.1.8\n"
                                  "\tSTALE           <20> -         B <ACTIVE>\n"
                                  "Looking up status of 999.1.1.1\n"
                                  "\tMALFORMED       <20> -         B <ACTIVE>\n",
                                  found);
    QCOMPARE(found.size(), std::size_t{2});
    bool hasNas     = false;
    bool hasDesktop = false;
    for (const auto& [_k, d] : found) {
        if (d.server == "NAS" && d.address == "192.168.1.5")
            hasNas = true;
        if (d.server == "DESKTOP")
            hasDesktop = true;
    }
    QVERIFY(hasNas);
    QVERIFY(hasDesktop);
}

void CNetworkServiceTest::mergesMdnsNamesWithNetbiosAddresses() {
    std::map<std::string, SDiscoveredServer> found;
    CSmbDiscovery::parseNmblookup("192.168.1.5 *<00>\n"
                                  "Looking up status of 192.168.1.5\n"
                                  "\tNAS             <20> -         B <ACTIVE>\n",
                                  found);
    CSmbDiscovery::addAvahiRecord("NAS", "_smb._tcp", "nas.local", "192.168.1.5", found);
    QCOMPARE(found.size(), std::size_t{1});
    QCOMPARE(found.begin()->second.server, std::string("nas.local"));
    QCOMPARE(found.begin()->second.name, std::string("NAS"));
}

void CNetworkServiceTest::readsGioNetworkServers() {
    std::map<std::string, SDiscoveredServer> found;
    CSmbDiscovery::parseGioNetwork("wsdd-server-studio\t0\t(shortcut)\tstandard::target-uri=smb://studio/\n"
                                   "smb-server-ipv6\t0\t(shortcut)\tstandard::target-uri=smb://[2001:db8::5]:1445/\n"
                                   "smb-server-missing\n"
                                   "smb://not-a-target/\n"
                                   "smb-workgroup\t0\t(shortcut)\tstandard::target-uri=smb:///\n"
                                   "smb-server-invalid\t0\t(shortcut)\tstandard::target-uri=smb://[broken/\n"
                                   "smb-server-credentials\t0\t(shortcut)\tstandard::target-uri=smb://alice@private/\n"
                                   "dnssd-server-printer\t0\t(shortcut)\tstandard::target-uri=ipp://printer/\n",
                                   found);
    QCOMPARE(found.size(), std::size_t{2});
    QCOMPARE(found.at("studio").server, std::string("studio"));
    QCOMPARE(found.at("2001:db8::5").server, std::string("[2001:db8::5]:1445"));
}

void CNetworkServiceTest::readsSmbclientShareList() {
    const std::string out = "Disk|media|Media library\n"
                            "Disk|backup|Snapshots\n"
                            "IPC|IPC$|IPC Service\n"
                            "Disk|print$|Printer drivers\n"
                            "Disk|MEDIA|Duplicate\n";
    QCOMPARE(CSmbDiscovery::parseSmbclientShares(out), (std::vector<std::string>{"backup", "media"}));
}

void CNetworkServiceTest::readsWsDiscoveryResponses() {
    const std::string                        xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                                   "<soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\"\n"
                                                   " xmlns:d=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\"\n"
                                                   " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\">\n"
                                                   " <soap:Body>\n"
                                                   "  <d:ProbeMatches><d:ProbeMatch>\n"
                                                   "   <d:XAddrs>http://192.168.1.5:5357/abc/</d:XAddrs>\n"
                                                   "   <wsdp:Computer>STUDIO</wsdp:Computer>\n"
                                                   "  </d:ProbeMatch></d:ProbeMatches>\n"
                                                   " </soap:Body>\n"
                                                   "</soap:Envelope>";
    std::map<std::string, SDiscoveredServer> found;
    CSmbDiscovery::parseWsDiscoveryResponse(xml, found);
    QCOMPARE(found.size(), std::size_t{1});
    const auto& first = found.begin()->second;
    QCOMPARE(first.server, std::string("STUDIO"));
    QCOMPARE(first.name, std::string("STUDIO"));
    QCOMPARE(first.address, std::string("192.168.1.5"));
    QCOMPARE(first.source, std::string("ws-discovery"));
}

void CNetworkServiceTest::extractsHostsFromUrls() {
    QCOMPARE(CSmbDiscovery::hostFromUrl("http://192.168.1.5:5357/abc/"), std::optional<std::string>("192.168.1.5"));
    QCOMPARE(CSmbDiscovery::hostFromUrl("http://[fe80::1]:5357/x"), std::optional<std::string>("fe80::1"));
    QCOMPARE(CSmbDiscovery::hostFromUrl("http://nas.local/"), std::optional<std::string>("nas.local"));
    QVERIFY(!CSmbDiscovery::hostFromUrl("").has_value());
}

void CNetworkServiceTest::ignoresUnrelatedTagsWithSamePrefix() {
    const std::string xml = "<d:XAddrsFoo>nope</d:XAddrsFoo><d:XAddrs>http://10.0.0.2:1/x</d:XAddrs>";
    QCOMPARE(CSmbDiscovery::xmlTagText(xml, "d:XAddrs"), std::optional<std::string_view>("http://10.0.0.2:1/x"));
}

void CNetworkServiceTest::remotePathUsesMostSpecificMount() {
    const std::string mounts = "//nas/roms /mnt/nas cifs rw 0 0\n"
                               "/dev/sda1 /mnt/nas/local ext4 rw 0 0\n";
    QVERIFY(CNetworkService::remoteMountForPath("/mnt/nas/roms", mounts));
    QVERIFY(!CNetworkService::remoteMountForPath("/mnt/nas/local/games", mounts));
    QVERIFY(!CNetworkService::remoteMountForPath("/mnt/nas-backup", mounts));
}

void CNetworkServiceTest::remotePathUnescapesMountPoint() {
    const std::string mounts = "//nas/roms /mnt/NAS\\040Share cifs rw 0 0\n";
    QVERIFY(CNetworkService::remoteMountForPath("/mnt/NAS Share/games", mounts));
}

void CNetworkServiceTest::smbSpaceMetricsReportUsedAndAvailableBytes() {
    QCOMPARE(CNetworkService::spaceMetrics(100, 25), (std::pair<std::uint64_t, std::uint64_t>{75, 25}));
    QCOMPARE(CNetworkService::spaceMetrics(100, 150), (std::pair<std::uint64_t, std::uint64_t>{0, 100}));
}

void CNetworkServiceTest::smbUriBuilding() {
    auto p = sampleSmbProfile();
    QCOMPARE(CNetworkService::buildUri(p), std::string("smb://WORKGROUP;alice@nas.local/media/movies"));
    p.port = 445;
    QCOMPARE(CNetworkService::buildUri(p), std::string("smb://WORKGROUP;alice@nas.local:445/media/movies"));
}

void CNetworkServiceTest::webdavUriBuilding() {
    SNetworkProfile p{
        .id       = "dav1",
        .protocol = ENetworkProtocol::Webdav,
        .name     = "Nextcloud",
        .server   = "cloud.example.com",
        .share    = "/remote.php/dav/files/alice/",
        .username = "alice",
        .domain   = {},
        .port     = std::nullopt,
        .ssl      = true,
        .remember = false,
    };
    QCOMPARE(CNetworkService::buildUri(p), std::string("davs://alice@cloud.example.com/remote.php/dav/files/alice"));

    auto insecure  = p;
    insecure.ssl   = false;
    insecure.port  = 8080;
    insecure.share = "webdav";
    insecure.username.clear();
    QCOMPARE(CNetworkService::buildUri(insecure), std::string("dav://cloud.example.com:8080/webdav"));
}

void CNetworkServiceTest::parseMountEntries() {
    const auto smb = CNetworkService::parseSmbMountEntry("smb-share:server=nas.local,share=media,user=alice");
    QVERIFY(smb.has_value());
    QCOMPARE(smb->server, std::string("nas.local"));
    QCOMPARE(smb->share, std::string("media"));
    QCOMPARE(smb->user, std::string("alice"));

    const auto dav = CNetworkService::parseDavMountEntry("dav:host=cloud.example.com,ssl=true,prefix=/remote.php/webdav,user=alice");
    QVERIFY(dav.has_value());
    QCOMPARE(dav->host, std::string("cloud.example.com"));
    QVERIFY(dav->ssl);
    QCOMPARE(dav->prefix, std::string("/remote.php/webdav"));
    QCOMPARE(dav->user, std::string("alice"));
}

void CNetworkServiceTest::parsesKernelCifsMountsAndUsage() {
    const std::string line = "//192.168.99.50/Share1 /mnt/nas/LAN/Share1 cifs rw,relatime 0 0";
    QCOMPARE(CNetworkService::parseCifsMountLine(line, "192.168.99.50", "share1"), std::optional<std::filesystem::path>("/mnt/nas/LAN/Share1"));
    QVERIFY(!CNetworkService::parseCifsMountLine(line, "192.168.1.50", "share1").has_value());

    const auto [total, used, free, pct] = CNetworkService::computeUsage(200, 50);
    QCOMPARE(total, std::uint64_t{200});
    QCOMPARE(used, std::uint64_t{150});
    QCOMPARE(free, std::uint64_t{50});
    QCOMPARE(pct, 75.0);
    QCOMPARE(std::get<3>(CNetworkService::computeUsage(0, 0)), 0.0);
}

void CNetworkServiceTest::friendlyGvfsMountNameExtractsShareOrServer() {
    QCOMPARE(CNetworkService::friendlyGvfsMountName("smb-share:server=192.168.1.50,share=share3,user=haris"), std::optional<std::string>("share3"));
    QCOMPARE(CNetworkService::friendlyGvfsMountName("smb-share:server=nas.local,share=,user=alice"), std::optional<std::string>("nas.local"));
    QVERIFY(!CNetworkService::friendlyGvfsMountName("unrelated-dir").has_value());
}

void CNetworkServiceTest::buildUriBracketsIpv6AndSanitizesHost() {
    auto p   = sampleSmbProfile();
    p.server = "fe80::1";
    p.port   = std::nullopt;
    QCOMPARE(CNetworkService::buildUri(p), std::string("smb://WORKGROUP;alice@[fe80::1]/media/movies"));

    p.server = "evil@nas.local/inject?q#f";
    QCOMPARE(CNetworkService::buildUri(p), std::string("smb://WORKGROUP;alice@evilnas.localinjectqf/media/movies"));
}

void CNetworkServiceTest::shareServiceAuthSanitizationStreamingAndRateLimit() {
    QVERIFY(CShareService::constantTimeEqual("secret123", "secret123"));
    QVERIFY(!CShareService::constantTimeEqual("secret", "secret123"));
    QVERIFY(!CShareService::constantTimeEqual("secret123", "secret124"));

    QCOMPARE(CShareService::sanitizeDispositionFilename("a\"b\r\nX-Injected: 1.txt"), std::string("abX-Injected: 1.txt"));
    QCOMPARE(CShareService::sanitizeDispositionFilename("\r\n\""), std::string("download"));

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const std::filesystem::path filePath = std::filesystem::path(tmpDir.path().toStdString()) / "hello\"world.txt";
    const std::string           payload(200 * 1024, 'Z');
    QVERIFY(writeAtomic(filePath, std::string_view{payload}).has_value());

    CShareService svc;
    SShareConfig  cfg;
    cfg.targetPath           = filePath;
    cfg.password             = "s3cr3t";
    cfg.maxRequestsPerMinute = 3;
    cfg.useCloudflared       = false;
    const auto urlRes        = svc.startShare(cfg);
    QVERIFY(urlRes.has_value());

    const QUrl    u(*urlRes);
    const quint16 port = static_cast<quint16>(u.port());
    QVERIFY(port > 0);

    auto sendRaw = [&](const QByteArray& req) -> QByteArray {
        QTcpSocket sock;
        sock.connectToHost(QHostAddress::LocalHost, port);
        if (!sock.waitForConnected(2000))
            return {};
        sock.write(req);
        sock.flush();
        QByteArray    out;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 3000) {
            QCoreApplication::processEvents();
            if (sock.bytesAvailable() > 0)
                out.append(sock.readAll());
            if (sock.state() == QAbstractSocket::UnconnectedState) {
                out.append(sock.readAll());
                break;
            }
            sock.waitForReadyRead(20);
        }
        return out;
    };

    // 1. Prefix-bypass password must be rejected with 401.
    const QByteArray r1 = sendRaw("GET / HTTP/1.1\r\nHost: localhost\r\nX-Loaf-Password: s3cr3tExtra\r\n\r\n");
    QVERIFY2(r1.startsWith("HTTP/1.1 401 "), r1.constData());

    // 2. Exact password streams full 200 KiB payload with sanitized Content-Disposition.
    const QByteArray r2 = sendRaw("GET / HTTP/1.1\r\nHost: localhost\r\nX-Loaf-Password: s3cr3t\r\n\r\n");
    QVERIFY2(r2.startsWith("HTTP/1.1 200 "), r2.left(200).constData());
    const qsizetype sep = r2.indexOf("\r\n\r\n");
    QVERIFY(sep > 0);
    const QByteArray headers = r2.left(sep);
    const QByteArray body    = r2.mid(sep + 4);
    QVERIFY(headers.contains("filename=\"helloworld.txt\""));
    QCOMPARE(body.size(), static_cast<qsizetype>(payload.size()));
    QCOMPARE(body, QByteArray(payload.data(), static_cast<qsizetype>(payload.size())));

    // 3. Third request succeeds (3/3), fourth hits 429 rate limit.
    const QByteArray r3 = sendRaw("HEAD / HTTP/1.1\r\nHost: localhost\r\nX-Loaf-Password: s3cr3t\r\n\r\n");
    QVERIFY2(r3.startsWith("HTTP/1.1 200 "), r3.constData());
    const QByteArray r4 = sendRaw("HEAD / HTTP/1.1\r\nHost: localhost\r\nX-Loaf-Password: s3cr3t\r\n\r\n");
    QVERIFY2(r4.startsWith("HTTP/1.1 429 "), r4.constData());

    // 4. Stopping share while multiple clients are connected must not invalidate the client map.
    std::array<QTcpSocket, 3> idleClients;
    for (QTcpSocket& client : idleClients) {
        client.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(client.waitForConnected(2000));
    }
    QCoreApplication::processEvents();

    svc.stopShare();
    QVERIFY(!svc.isActive());
    QCoreApplication::processEvents();
}

void CNetworkServiceTest::matchesGioPromptsAuthErrorsAndGuestProfile() {
    QCOMPARE(CNetworkService::matchGioPrompt("Authentication Required\nUser [alice]: "), EGioPrompt::Username);
    QCOMPARE(CNetworkService::matchGioPrompt("User: "), EGioPrompt::Username);
    QCOMPARE(CNetworkService::matchGioPrompt("Domain [WORKGROUP]: "), EGioPrompt::Domain);
    QCOMPARE(CNetworkService::matchGioPrompt("Domain: "), EGioPrompt::Domain);
    QCOMPARE(CNetworkService::matchGioPrompt("Password: "), EGioPrompt::Password);
    QCOMPARE(CNetworkService::matchGioPrompt("Password for share Public: "), EGioPrompt::Password);
    QCOMPARE(CNetworkService::matchGioPrompt("Enter user and password for share Public on 192.168.1.5:"), EGioPrompt::None);
    QCOMPARE(CNetworkService::matchGioPrompt("Authentication Required\n"), EGioPrompt::None);

    QVERIFY(CNetworkService::isMountAuthError("gio: smb://win/share: Failed to mount Windows share: Permission denied"));
    QVERIFY(CNetworkService::isMountAuthError("gio: smb://win/share: Failed to mount Windows share: Invalid argument"));
    QVERIFY(CNetworkService::isMountAuthError("Logon failure"));
    QVERIFY(CNetworkService::isMountAuthError("NT_STATUS_ACCESS_DENIED: Access denied"));
    QVERIFY(!CNetworkService::isMountAuthError("gio: smb://win/share: Failed to mount Windows share: Host is unreachable"));

    SNetworkProfile p = sampleSmbProfile();
    p.username.clear();
    p.domain.clear();
    const SNetworkProfile guest = CNetworkService::buildGuestProfile(p);
    QCOMPARE(guest.username, std::string("guest"));
    QCOMPARE(guest.domain, std::string("WORKGROUP"));
    QCOMPARE(CNetworkService::buildUri(guest), std::string("smb://WORKGROUP;guest@nas.local/media/movies"));

    QCOMPARE(CNetworkService::percentDecode("My%20Share%2B1"), std::string("My Share+1"));
    QCOMPARE(CNetworkService::percentDecode("100%"), std::string("100%"));
}

void CNetworkServiceTest::findsPercentEncodedGvfsMountsAndUnmountTarget() {
    QTemporaryDir rtDir;
    QVERIFY(rtDir.isValid());
    const QByteArray            oldRt    = qgetenv("XDG_RUNTIME_DIR");
    const std::filesystem::path gvfsRoot = std::filesystem::path(rtDir.path().toStdString()) / "gvfs";
    const std::filesystem::path mountDir = gvfsRoot / "smb-share:domain=WORKGROUP,server=win.local,share=my%20share,user=guest";
    std::filesystem::create_directories(mountDir);
    qputenv("XDG_RUNTIME_DIR", rtDir.path().toUtf8());

    SNetworkProfile p;
    p.protocol = ENetworkProtocol::Smb;
    p.server   = "win.local";
    p.share    = "My Share";

    const auto mp = CNetworkService::findMountPoint(p);
    QVERIFY(mp.has_value());
    QCOMPARE(*mp, mountDir);
    QCOMPARE(CNetworkService::unmountTarget(p), mountDir.string());

    if (oldRt.isEmpty())
        qunsetenv("XDG_RUNTIME_DIR");
    else
        qputenv("XDG_RUNTIME_DIR", oldRt);
}

void CNetworkServiceTest::avahiBrowserAndKeyringFailGracefullyWithoutDaemon() {
    bool       done = false;
    QEventLoop loop;
    CAvahiSmbBrowser::start(400, [&done, &loop](std::vector<SAvahiServiceRecord>) {
        done = true;
        loop.quit();
    });
    if (!done)
        loop.exec();
    QVERIFY(done);

    const SNetworkProfile probe{
        .id       = "nonexistent-probe",
        .protocol = ENetworkProtocol::Smb,
        .name     = "Probe",
        .server   = "loaf-nonexistent-test-host.invalid",
        .share    = "none",
        .username = "loaf-test-nobody",
        .domain   = {},
        .port     = std::nullopt,
        .ssl      = false,
        .remember = false,
    };
    QVERIFY(!CNetworkKeyring::storePassword(probe, ""));
    QVERIFY(!CNetworkKeyring::lookupPassword(probe).has_value());

    bool       lookupDone = false;
    QEventLoop lookupLoop;
    CNetworkKeyring::startLookupPassword(probe, [&lookupDone, &lookupLoop](std::optional<std::string> pw) {
        QVERIFY(!pw.has_value());
        lookupDone = true;
        lookupLoop.quit();
    });
    if (!lookupDone)
        lookupLoop.exec();
    QVERIFY(lookupDone);
}

void CNetworkServiceTest::buildsSftpFtpAndRcloneUrisAndMetadata() {
    QCOMPARE(CNetworkService::parseProtocol("sftp"), ENetworkProtocol::Sftp);
    QCOMPARE(CNetworkService::parseProtocol("ftp"), ENetworkProtocol::Ftp);
    QCOMPARE(CNetworkService::parseProtocol("ftps"), ENetworkProtocol::Ftp);
    QCOMPARE(CNetworkService::parseProtocol("rclone"), ENetworkProtocol::Rclone);
    QCOMPARE(CNetworkService::parseProtocol("webdav"), ENetworkProtocol::Webdav);
    QCOMPARE(CNetworkService::parseProtocol("unknown"), ENetworkProtocol::Smb);

    SNetworkProfile sftp;
    sftp.protocol = ENetworkProtocol::Sftp;
    sftp.server   = "dev.example.com";
    sftp.share    = "/srv/my files";
    sftp.username = "alice";
    sftp.port     = 2222;
    QCOMPARE(CNetworkService::buildUri(sftp), std::string("sftp://alice@dev.example.com:2222/srv/my%20files"));
    QCOMPARE(sftp.protocolStr(), std::string_view("sftp"));
    QCOMPARE(sftp.protocolIcon(), std::string_view("folder-simple-lock"));

    SNetworkProfile ftp;
    ftp.protocol = ENetworkProtocol::Ftp;
    ftp.server   = "ftp.example.com";
    ftp.share    = "pub";
    ftp.ssl      = false;
    QCOMPARE(CNetworkService::buildUri(ftp), std::string("ftp://ftp.example.com/pub"));
    ftp.ssl      = true;
    ftp.username = "bob";
    ftp.port     = 2121;
    QCOMPARE(CNetworkService::buildUri(ftp), std::string("ftps://bob@ftp.example.com:2121/pub"));
    QCOMPARE(ftp.protocolIcon(), std::string_view("swap"));

    SNetworkProfile rc;
    rc.protocol = ENetworkProtocol::Rclone;
    rc.server   = "gdrive:";
    rc.share    = "Documents/Work";
    QCOMPARE(CNetworkService::buildUri(rc), std::string("rclone://gdrive/Documents/Work"));
    QCOMPARE(rc.protocolIcon(), std::string_view("cloud"));
}

void CNetworkServiceTest::parsesSftpAndFtpMountEntries() {
    const auto sftp = CNetworkService::parseSftpMountEntry("sftp:host=dev.example.com,port=2222,user=alice");
    QVERIFY(sftp.has_value());
    QCOMPARE(sftp->host, std::string("dev.example.com"));
    QCOMPARE(sftp->user, std::string("alice"));
    QCOMPARE(sftp->port, std::optional<std::uint16_t>(2222));
    QCOMPARE(CNetworkService::friendlyGvfsMountName("sftp:host=dev.example.com,user=alice"), std::optional<std::string>("dev.example.com"));

    const auto ftp = CNetworkService::parseFtpMountEntry("ftp:host=ftp.example.com,port=21,user=anonymous");
    QVERIFY(ftp.has_value());
    QCOMPARE(ftp->host, std::string("ftp.example.com"));
    QCOMPARE(ftp->user, std::string("anonymous"));
    QVERIFY(!ftp->ssl);
    QCOMPARE(ftp->port, std::optional<std::uint16_t>(21));

    const auto ftps = CNetworkService::parseFtpMountEntry("ftps:host=secure.example.com,user=bob");
    QVERIFY(ftps.has_value());
    QCOMPARE(ftps->host, std::string("secure.example.com"));
    QVERIFY(ftps->ssl);
    QCOMPARE(CNetworkService::friendlyGvfsMountName("ftps:host=secure.example.com,user=bob"), std::optional<std::string>("secure.example.com"));
}

void CNetworkServiceTest::matchesSftpHostKeyAndPassphrasePrompts() {
    const std::string gioHostKey = "The identity of the remote computer (192.168.1.10) is unknown.\n"
                                   "The identity sent by the remote computer is \"SHA256:abc123\".\n"
                                   "[1] Log In Anyway\n"
                                   "[2] Cancel\n"
                                   "Choice: ";
    QCOMPARE(CNetworkService::matchGioPrompt(gioHostKey), EGioPrompt::HostKeyConfirm);
    QCOMPARE(CNetworkService::matchGioPrompt("The authenticity of host 'example.com' can't be established.\nAre you sure you want to continue connecting (yes/no)?"),
             EGioPrompt::HostKeyConfirm);
    QCOMPARE(CNetworkService::matchGioPrompt("Enter passphrase for key '/home/alice/.ssh/id_ed25519': "), EGioPrompt::Passphrase);
    QVERIFY(CNetworkService::isMountAuthError("gio: sftp://example.com/: Permission denied (publickey,password)."));
    QVERIFY(CNetworkService::isMountAuthError("gio: ftp://example.com/: 530 Login incorrect."));
}

void CNetworkServiceTest::buildsKeyringAttributesForSftpFtpAndSkipsRclone() {
    SNetworkProfile sftp;
    sftp.protocol = ENetworkProtocol::Sftp;
    sftp.server   = "ssh.example.com";
    sftp.username = "alice";
    sftp.port     = 2222;
    const std::vector<std::string> expectedSftp{
        "xdg:schema", std::string(CNetworkKeyring::kGvfsSchema), "server", "ssh.example.com", "protocol", "sftp", "user", "alice", "port", "2222",
    };
    QCOMPARE(CNetworkKeyring::keyringAttributes(sftp), expectedSftp);

    SNetworkProfile ftp;
    ftp.protocol = ENetworkProtocol::Ftp;
    ftp.server   = "ftp.example.com";
    ftp.username = "bob";
    const std::vector<std::string> expectedFtp{
        "xdg:schema", std::string(CNetworkKeyring::kGvfsSchema), "server", "ftp.example.com", "protocol", "ftp", "user", "bob",
    };
    QCOMPARE(CNetworkKeyring::keyringAttributes(ftp), expectedFtp);

    SNetworkProfile rc;
    rc.protocol = ENetworkProtocol::Rclone;
    rc.server   = "gdrive";
    QVERIFY(CNetworkKeyring::keyringAttributes(rc).empty());
    QVERIFY(!CNetworkKeyring::lookupPassword(rc).has_value());
    QVERIFY(!CNetworkKeyring::storePassword(rc, "secret"));
}

QTEST_GUILESS_MAIN(CNetworkServiceTest)
#include "TestNetworkService.moc"
