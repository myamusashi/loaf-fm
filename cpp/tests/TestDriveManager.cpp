#include "../src/core/Message.hpp"
#include "../src/desktop/DriveManager.hpp"

#include "qtest.h"

#include <string>
#include <vector>

using namespace loaf;

namespace {

    SUdisksDrive makeDrive(std::string path, std::string model, std::string bus = {}, bool removable = false) {
        SUdisksDrive d;
        d.objectPath     = std::move(path);
        d.model          = std::move(model);
        d.connectionBus  = std::move(bus);
        d.removable      = removable;
        d.mediaRemovable = removable;
        d.ejectable      = removable;
        return d;
    }

    SUdisksBlock makeBlock(std::string path, std::string device, std::string drivePath, std::uint64_t size) {
        SUdisksBlock b;
        b.objectPath = std::move(path);
        b.device     = std::move(device);
        b.drivePath  = std::move(drivePath);
        b.size       = size;
        return b;
    }

    SUdisksSnapshot sampleUdisksSnapshot() {
        SUdisksSnapshot   snap;
        const std::string ssd   = "/org/freedesktop/UDisks2/drives/Samsung_SSD";
        const std::string usb   = "/org/freedesktop/UDisks2/drives/SanDisk";
        const std::string vault = "/org/freedesktop/UDisks2/drives/Vault";
        snap.drives.emplace(ssd, makeDrive(ssd, "Samsung SSD"));
        snap.drives.emplace(usb, makeDrive(usb, "SanDisk ", "usb", true));
        snap.drives.emplace(vault, makeDrive(vault, "Vault", "usb", true));

        auto nvme              = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1", "/dev/nvme0n1", ssd, 512110190592);
        nvme.hasPartitionTable = true;

        auto p1               = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1p1", "/dev/nvme0n1p1", ssd, 629145600);
        p1.partitionTablePath = nvme.objectPath;
        p1.idType             = "vfat";
        p1.idUsage            = "filesystem";
        p1.hasFilesystem      = true;
        p1.mountPoints        = {"/boot/efi"};

        auto p2               = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1p2", "/dev/nvme0n1p2", ssd, 500000000000);
        p2.partitionTablePath = nvme.objectPath;
        p2.idLabel            = "fedora";
        p2.idType             = "btrfs";
        p2.idUsage            = "filesystem";
        p2.hasFilesystem      = true;
        p2.mountPoints        = {"/home", "/"};

        auto p3               = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1p3", "/dev/nvme0n1p3", ssd, 8000000000);
        p3.partitionTablePath = nvme.objectPath;
        p3.idType             = "swap";
        p3.idUsage            = "other";

        auto sdb              = makeBlock("/org/freedesktop/UDisks2/block_devices/sdb", "/dev/sdb", usb, 32000000000);
        sdb.hasPartitionTable = true;

        auto sdb1               = makeBlock("/org/freedesktop/UDisks2/block_devices/sdb1", "/dev/sdb1", usb, 32000000000);
        sdb1.partitionTablePath = sdb.objectPath;
        sdb1.idLabel            = "STICK";
        sdb1.idType             = "exfat";
        sdb1.idUsage            = "filesystem";
        sdb1.hasFilesystem      = true;

        auto sdc              = makeBlock("/org/freedesktop/UDisks2/block_devices/sdc", "/dev/sdc", vault, 64000000000);
        sdc.hasPartitionTable = true;

        auto sdc1               = makeBlock("/org/freedesktop/UDisks2/block_devices/sdc1", "/dev/sdc1", vault, 64000000000);
        sdc1.partitionTablePath = sdc.objectPath;
        sdc1.cleartextPath      = "/";
        sdc1.idType             = "crypto_LUKS";
        sdc1.idUsage            = "crypto";
        sdc1.hasEncrypted       = true;

        auto loop0          = makeBlock("/org/freedesktop/UDisks2/block_devices/loop0", "/dev/loop0", {}, 1);
        loop0.idType        = "squashfs";
        loop0.idUsage       = "filesystem";
        loop0.isLoop        = true;
        loop0.hasFilesystem = true;
        loop0.mountPoints   = {"/snap/x"};

        snap.blocks = {nvme, p1, p2, p3, sdb, sdb1, sdc, sdc1, loop0};
        return snap;
    }

} // namespace

class CDriveManagerTest : public QObject {
    Q_OBJECT
  private Q_SLOTS:
    void parsesDrives();
    void mapsUnlockedLuksCleartextToBackingDisk();
    void disambiguatesDuplicateLabels();
    void mountpointChoiceIsIndependentOfListingOrder();
    void objectPaths();
    void parsesMtpDevicesMetadata();
    void parsesEmptyMtpList();
    void rejectsAmbiguousMtpIdentityAndBlockActions();
    void listsThisMachine();
};

void CDriveManagerTest::parsesDrives() {
    const auto drives = CDriveManager::parseUdisksSnapshot(
        sampleUdisksSnapshot(),
        [](std::string_view m) -> std::optional<std::pair<std::uint64_t, std::uint64_t>> {
            if (m == "/")
                return std::make_pair(std::uint64_t{1000}, std::uint64_t{250});
            return std::nullopt;
        },
        [](std::string_view) { return false; });

    std::vector<std::string> devices;
    for (const auto& d : drives)
        devices.push_back(d.device);
    QCOMPARE(devices, (std::vector<std::string>{"/dev/nvme0n1p2", "/dev/sdb1", "/dev/sdc1"}));

    const auto& root = drives[0];
    QCOMPARE(root.name, SMessage::raw("fedora").toJsonString());
    QCOMPARE(root.mountPoint, std::string("/"));
    QCOMPARE(root.percent, 75.0);
    QVERIFY(!root.isExternal);

    const auto& usb = drives[1];
    QVERIFY(usb.isExternal);
    QVERIFY(!usb.isMounted);
    QCOMPARE(usb.disk, std::string("/dev/sdb"));

    QVERIFY(drives[2].isLocked);
}

void CDriveManagerTest::mapsUnlockedLuksCleartextToBackingDisk() {
    SUdisksSnapshot snap = sampleUdisksSnapshot();
    for (SUdisksBlock& b : snap.blocks) {
        if (b.objectPath == "/org/freedesktop/UDisks2/block_devices/sdc1")
            b.cleartextPath = "/org/freedesktop/UDisks2/block_devices/dm_2d0";
    }
    auto dm0              = makeBlock("/org/freedesktop/UDisks2/block_devices/dm_2d0", "/dev/dm-0", "/", 63990000000);
    dm0.cryptoBackingPath = "/org/freedesktop/UDisks2/block_devices/sdc1";
    dm0.idLabel           = "SECRET";
    dm0.idType            = "ext4";
    dm0.idUsage           = "filesystem";
    dm0.hasFilesystem     = true;
    dm0.mountPoints       = {"/run/media/user/SECRET"};
    snap.blocks.push_back(std::move(dm0));

    const auto drives =
        CDriveManager::parseUdisksSnapshot(snap, [](std::string_view) { return std::make_pair(std::uint64_t{100}, std::uint64_t{40}); }, [](std::string_view) { return false; });
    std::vector<std::string> devices;
    for (const auto& d : drives)
        devices.push_back(d.device);
    QCOMPARE(devices, (std::vector<std::string>{"/dev/nvme0n1p2", "/dev/sdb1", "/dev/dm-0"}));

    const auto& unlocked = drives[2];
    QVERIFY(unlocked.isEncrypted);
    QVERIFY(!unlocked.isLocked);
    QVERIFY(unlocked.isExternal);
    QCOMPARE(unlocked.cryptDevice, std::string("/dev/sdc1"));
    QCOMPARE(unlocked.disk, std::string("/dev/sdc"));
    QCOMPARE(unlocked.model, std::string("Vault"));
    QCOMPARE(unlocked.mountPoint, std::string("/run/media/user/SECRET"));
}

void CDriveManagerTest::disambiguatesDuplicateLabels() {
    SUdisksSnapshot   snap;
    const std::string drv = "/org/freedesktop/UDisks2/drives/FastNVMe";
    snap.drives.emplace(drv, makeDrive(drv, "FastNVMe"));

    auto nvme              = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1", "/dev/nvme0n1", drv, 500000000000);
    nvme.hasPartitionTable = true;

    auto p6               = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1p6", "/dev/nvme0n1p6", drv, 80000000000);
    p6.partitionTablePath = nvme.objectPath;
    p6.idLabel            = "linux-root";
    p6.idType             = "btrfs";
    p6.idUsage            = "filesystem";
    p6.hasFilesystem      = true;
    p6.mountPoints        = {"/var/log", "/"};

    auto p8               = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1p8", "/dev/nvme0n1p8", drv, 200000000000);
    p8.partitionTablePath = nvme.objectPath;
    p8.idLabel            = "linux-root";
    p8.idType             = "btrfs";
    p8.idUsage            = "filesystem";
    p8.hasFilesystem      = true;
    p8.mountPoints        = {"/home"};

    auto p9               = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1p9", "/dev/nvme0n1p9", drv, 50000000000);
    p9.partitionTablePath = nvme.objectPath;
    p9.idLabel            = "data";
    p9.idType             = "ext4";
    p9.idUsage            = "filesystem";
    p9.hasFilesystem      = true;

    auto p10               = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1p10", "/dev/nvme0n1p10", drv, 50000000000);
    p10.partitionTablePath = nvme.objectPath;
    p10.idLabel            = "data";
    p10.idType             = "ext4";
    p10.idUsage            = "filesystem";
    p10.hasFilesystem      = true;

    snap.blocks = {nvme, p6, p8, p9, p10};

    const auto d =
        CDriveManager::parseUdisksSnapshot(snap, [](std::string_view) { return std::make_pair(std::uint64_t{100}, std::uint64_t{50}); }, [](std::string_view) { return false; });
    QCOMPARE(d.size(), std::size_t{4});
    QCOMPARE(d[0].device, std::string("/dev/nvme0n1p6"));
    QCOMPARE(d[0].mountPoint, std::string("/"));
    QCOMPARE(d[0].name, SMessage::raw("linux-root (/)").toJsonString());

    QCOMPARE(d[1].device, std::string("/dev/nvme0n1p8"));
    QCOMPARE(d[1].mountPoint, std::string("/home"));
    QCOMPARE(d[1].name, SMessage::raw("linux-root (/home)").toJsonString());

    QCOMPARE(d[2].device, std::string("/dev/nvme0n1p9"));
    QCOMPARE(d[2].name, SMessage::raw("data (nvme0n1p9)").toJsonString());

    QCOMPARE(d[3].device, std::string("/dev/nvme0n1p10"));
    QCOMPARE(d[3].name, SMessage::raw("data (nvme0n1p10)").toJsonString());
}

void CDriveManagerTest::mountpointChoiceIsIndependentOfListingOrder() {
    const std::vector<std::string> a{"/var/log", "/home", "/"};
    const std::vector<std::string> b{"/", "/home", "/var/log"};
    const std::vector<std::string> c{"/var/log", "/mnt/z", "/mnt/a"};
    const std::vector<std::string> d{"/mnt/a", "/mnt/z", "/var/log"};
    const std::vector<std::string> e{"/home"};
    QCOMPARE(CDriveManager::selectMountpoint(a), std::string("/"));
    QCOMPARE(CDriveManager::selectMountpoint(b), std::string("/"));
    QCOMPARE(CDriveManager::selectMountpoint(c), std::string("/mnt/a"));
    QCOMPARE(CDriveManager::selectMountpoint(d), std::string("/mnt/a"));
    QCOMPARE(CDriveManager::selectMountpoint(e), std::string("/home"));
}

void CDriveManagerTest::objectPaths() {
    QCOMPARE(CDriveManager::udisksObjectPath("/dev/sdb1"), std::string("/org/freedesktop/UDisks2/block_devices/sdb1"));
    QCOMPARE(CDriveManager::udisksObjectPath("/dev/dm-0"), std::string("/org/freedesktop/UDisks2/block_devices/dm_2d0"));
}

void CDriveManagerTest::parsesMtpDevicesMetadata() {
    const std::string json = R"json([
      {
        "name": "Redmi K20 Pro",
        "udi": "/test/phone",
        "url": "mtp://loaf/2f746573742f70686f6e65",
        "model": "Redmi K20 Pro",
        "icon": "device-mobile",
        "total_bytes": 116933570560,
        "free_bytes": 85724872704
      }
    ])json";
    const auto        d    = CDriveManager::parseMtpDevices(json);
    QCOMPARE(d.size(), std::size_t{1});
    const auto& phone = d[0];
    QCOMPARE(phone.name, SMessage::raw("Redmi K20 Pro").toJsonString());
    QCOMPARE(phone.device, std::string("mtp://loaf/2f746573742f70686f6e65/"));
    QVERIFY(!phone.isMounted);
    QVERIFY(phone.mountPoint.empty());
    QCOMPARE(phone.provider, std::string("mtp"));
    QCOMPARE(phone.icon, std::string("device-mobile"));
    QVERIFY(phone.isExternal);
    QVERIFY(!phone.isLocked);
    QCOMPARE(phone.fsType, std::string("mtp"));
    QCOMPARE(phone.totalBytes, std::uint64_t{116933570560});
    QCOMPARE(phone.freeBytes, std::uint64_t{85724872704});
    QCOMPARE(phone.usedBytes, std::uint64_t{116933570560 - 85724872704});
    QVERIFY(phone.percent > 0.0);
}

void CDriveManagerTest::parsesEmptyMtpList() {
    QVERIFY(CDriveManager::parseMtpDevices("[]").empty());
    QVERIFY(CDriveManager::parseMtpDevices("not-json").empty());
}

void CDriveManagerTest::rejectsAmbiguousMtpIdentityAndBlockActions() {
    QVERIFY(CDriveManager::parseMtpDevices(R"([{"name":"Phone","url":"mtp:/"}])").empty());
    const std::string uri = "mtp://loaf/2f746573742f70686f6e65";
    QVERIFY(!CDriveManager::mount(uri).has_value());
    QVERIFY(!CDriveManager::unmount(uri).has_value());
    QVERIFY(!CDriveManager::lock(uri).has_value());
    QVERIFY(!CDriveManager::unlock(uri, "unused").has_value());
    QVERIFY(!CDriveManager::eject(uri, {}).has_value());
    QVERIFY(!CDriveManager::setLabel(uri, "Phone").has_value());
}

void CDriveManagerTest::listsThisMachine() {
    const auto drives = CDriveManager::list();
    Q_UNUSED(drives);
    QVERIFY(true);
}

QTEST_MAIN(CDriveManagerTest)
#include "TestDriveManager.moc"
