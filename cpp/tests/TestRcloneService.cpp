#include "../src/network/RcloneService.hpp"

#include "qtest.h"

#include <string>

using namespace loaf;

class CRcloneServiceTest : public QObject {
    Q_OBJECT

  private Q_SLOTS:
    void normalizesRemoteNamesAndCacheModes();
    void buildsRemoteSpecs();
    void parsesListRemotesOutput();
    void parsesRcloneMountsAndFindsMountPoint();
    void buildsSafeMountPoints();
};

void CRcloneServiceTest::normalizesRemoteNamesAndCacheModes() {
    QCOMPARE(CRcloneService::normalizeRemoteName("gdrive:"), std::string("gdrive"));
    QCOMPARE(CRcloneService::normalizeRemoteName("  my-s3:bucket/sub "), std::string("my-s3"));
    QCOMPARE(CRcloneService::normalizeRemoteName("work/bad\\name"), std::string("workbadname"));
    QCOMPARE(CRcloneService::normalizeRemoteName("   "), std::string());

    QCOMPARE(CRcloneService::sanitizeVfsCacheMode("writes"), std::string("writes"));
    QCOMPARE(CRcloneService::sanitizeVfsCacheMode("FULL"), std::string("full"));
    QCOMPARE(CRcloneService::sanitizeVfsCacheMode("minimal"), std::string("minimal"));
    QCOMPARE(CRcloneService::sanitizeVfsCacheMode("off"), std::string("off"));
    QCOMPARE(CRcloneService::sanitizeVfsCacheMode("invalid;rm -rf /"), std::string("writes"));
}

void CRcloneServiceTest::buildsRemoteSpecs() {
    SNetworkProfile p;
    p.protocol = ENetworkProtocol::Rclone;
    p.server   = "gdrive:";
    p.share    = "";
    QCOMPARE(CRcloneService::buildRemoteSpec(p), std::string("gdrive:"));

    p.share = "/Documents/Work/";
    QCOMPARE(CRcloneService::buildRemoteSpec(p), std::string("gdrive:Documents/Work"));

    p.server = "  ";
    QCOMPARE(CRcloneService::buildRemoteSpec(p), std::string());
}

void CRcloneServiceTest::parsesListRemotesOutput() {
    const std::string out     = "gdrive:          drive\n"
                                "s3-prod:         s3\n"
                                "my cloud:        onedrive\n"
                                "\n"
                                "malformed-line-without-colon\n"
                                ":missing-name\n";
    const auto        remotes = CRcloneService::parseListRemotesOutput(out);
    QCOMPARE(remotes.size(), std::size_t{3});
    QCOMPARE(remotes[0].name, std::string("gdrive"));
    QCOMPARE(remotes[0].type, std::string("drive"));
    QCOMPARE(remotes[1].name, std::string("s3-prod"));
    QCOMPARE(remotes[1].type, std::string("s3"));
    QCOMPARE(remotes[2].name, std::string("my cloud"));
    QCOMPARE(remotes[2].type, std::string("onedrive"));
}

void CRcloneServiceTest::parsesRcloneMountsAndFindsMountPoint() {
    const std::string mounts = "/dev/nvme0n1p2 / ext4 rw,relatime 0 0\n"
                               "gdrive: /run/user/1000/loaf/rclone/gdrive-1 fuse.rclone rw,nosuid,nodev 0 0\n"
                               "my\\040cloud:Photos /run/user/1000/loaf/rclone/my_cloud fuse.rclone rw 0 0\n"
                               "other: /mnt/other fuse.sshfs rw 0 0\n";

    QCOMPARE(CRcloneService::parseRcloneMountLine("gdrive: /run/user/1000/loaf/rclone/gdrive-1 fuse.rclone rw 0 0", "gdrive:"),
             std::optional<std::filesystem::path>("/run/user/1000/loaf/rclone/gdrive-1"));
    QVERIFY(!CRcloneService::parseRcloneMountLine("other: /mnt/other fuse.sshfs rw 0 0", "other:").has_value());

    SNetworkProfile p1;
    p1.id       = "1";
    p1.protocol = ENetworkProtocol::Rclone;
    p1.server   = "gdrive";
    QCOMPARE(CRcloneService::findMountPoint(p1, mounts), std::optional<std::filesystem::path>("/run/user/1000/loaf/rclone/gdrive-1"));

    SNetworkProfile p2;
    p2.id       = "2";
    p2.protocol = ENetworkProtocol::Rclone;
    p2.server   = "my cloud";
    p2.share    = "/Photos/";
    QCOMPARE(CRcloneService::findMountPoint(p2, mounts), std::optional<std::filesystem::path>("/run/user/1000/loaf/rclone/my_cloud"));

    SNetworkProfile p3;
    p3.protocol = ENetworkProtocol::Rclone;
    p3.server   = "missing";
    QVERIFY(!CRcloneService::findMountPoint(p3, mounts).has_value());
}

void CRcloneServiceTest::buildsSafeMountPoints() {
    SNetworkProfile p;
    p.id          = "../../etc/passwd";
    p.protocol    = ENetworkProtocol::Rclone;
    p.server      = "..";
    const auto mp = CRcloneService::mountPointForProfile(p);
    QCOMPARE(mp.parent_path(), CRcloneService::mountBaseDir());
    const std::string fname = mp.filename().string();
    QVERIFY(!fname.empty());
    QVERIFY(fname != ".");
    QVERIFY(fname != "..");
    QVERIFY(fname.find('/') == std::string::npos);
}

QTEST_GUILESS_MAIN(CRcloneServiceTest)
#include "TestRcloneService.moc"
