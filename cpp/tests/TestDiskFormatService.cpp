#include "../src/core/DiskFormatController.hpp"
#include "../src/core/DriveController.hpp"
#include "../src/core/OperationTracker.hpp"
#include "../src/desktop/diskformat/Service.hpp"

#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qtest.h"

#include <string>

using namespace loaf;

namespace {

    SUdisksSnapshot buildMixedSnapshot() {
        SUdisksSnapshot snap;

        // 1. Eligible removable USB drive with 1 regular partition + 1 unlocked LUKS2 partition.
        SUdisksDrive usbDrive;
        usbDrive.objectPath    = "/org/freedesktop/UDisks2/drives/usb_flash";
        usbDrive.vendor        = "SanDisk";
        usbDrive.model         = "Ultra Fit";
        usbDrive.serial        = "ABC123";
        usbDrive.connectionBus = "usb";
        usbDrive.removable     = true;
        usbDrive.ejectable     = true;
        snap.drives.emplace(usbDrive.objectPath, usbDrive);

        SUdisksBlock usbDisk;
        usbDisk.objectPath         = "/org/freedesktop/UDisks2/block_devices/sdb";
        usbDisk.device             = "/dev/sdb";
        usbDisk.drivePath          = usbDrive.objectPath;
        usbDisk.size               = 32ULL * 1024ULL * 1024ULL * 1024ULL;
        usbDisk.hasPartitionTable  = true;
        usbDisk.partitionTableType = "gpt";
        snap.blocks.push_back(usbDisk);

        SUdisksBlock usbPart1;
        usbPart1.objectPath         = "/org/freedesktop/UDisks2/block_devices/sdb1";
        usbPart1.device             = "/dev/sdb1";
        usbPart1.drivePath          = usbDrive.objectPath;
        usbPart1.partitionTablePath = usbDisk.objectPath;
        usbPart1.partitionNumber    = 1;
        usbPart1.size               = 16ULL * 1024ULL * 1024ULL * 1024ULL;
        usbPart1.idLabel            = "DATA";
        usbPart1.idType             = "exfat";
        usbPart1.hasFilesystem      = true;
        usbPart1.mountPoints        = {"/run/media/user/DATA"};
        snap.blocks.push_back(usbPart1);

        SUdisksBlock usbPart2;
        usbPart2.objectPath         = "/org/freedesktop/UDisks2/block_devices/sdb2";
        usbPart2.device             = "/dev/sdb2";
        usbPart2.drivePath          = usbDrive.objectPath;
        usbPart2.partitionTablePath = usbDisk.objectPath;
        usbPart2.partitionNumber    = 2;
        usbPart2.size               = 16ULL * 1024ULL * 1024ULL * 1024ULL;
        usbPart2.idType             = "crypto_LUKS";
        usbPart2.hasEncrypted       = true;
        usbPart2.cleartextPath      = "/org/freedesktop/UDisks2/block_devices/dm_2d0";
        snap.blocks.push_back(usbPart2);

        SUdisksBlock usbClear;
        usbClear.objectPath        = "/org/freedesktop/UDisks2/block_devices/dm_2d0";
        usbClear.device            = "/dev/dm-0";
        usbClear.cryptoBackingPath = usbPart2.objectPath;
        usbClear.size              = 15ULL * 1024ULL * 1024ULL * 1024ULL;
        usbClear.idLabel           = "VAULT";
        usbClear.idType            = "ext4";
        usbClear.hasFilesystem     = true;
        usbClear.mountPoints       = {"/run/media/user/VAULT"};
        snap.blocks.push_back(usbClear);

        // 2. Internal NVMe disk (must be rejected).
        SUdisksDrive nvmeDrive;
        nvmeDrive.objectPath    = "/org/freedesktop/UDisks2/drives/nvme0";
        nvmeDrive.model         = "Samsung 990 Pro";
        nvmeDrive.connectionBus = "nvme";
        nvmeDrive.removable     = false;
        snap.drives.emplace(nvmeDrive.objectPath, nvmeDrive);

        SUdisksBlock nvmeDisk;
        nvmeDisk.objectPath = "/org/freedesktop/UDisks2/block_devices/nvme0n1";
        nvmeDisk.device     = "/dev/nvme0n1";
        nvmeDisk.drivePath  = nvmeDrive.objectPath;
        nvmeDisk.size       = 1000ULL * 1024ULL * 1024ULL * 1024ULL;
        nvmeDisk.hintSystem = true;
        snap.blocks.push_back(nvmeDisk);

        // 3. Removable USB drive hosting /boot (must be rejected completely).
        SUdisksDrive bootUsbDrive;
        bootUsbDrive.objectPath    = "/org/freedesktop/UDisks2/drives/usb_boot";
        bootUsbDrive.model         = "Live Boot USB";
        bootUsbDrive.connectionBus = "usb";
        bootUsbDrive.removable     = true;
        snap.drives.emplace(bootUsbDrive.objectPath, bootUsbDrive);

        SUdisksBlock bootUsbDisk;
        bootUsbDisk.objectPath        = "/org/freedesktop/UDisks2/block_devices/sdc";
        bootUsbDisk.device            = "/dev/sdc";
        bootUsbDisk.drivePath         = bootUsbDrive.objectPath;
        bootUsbDisk.size              = 8ULL * 1024ULL * 1024ULL * 1024ULL;
        bootUsbDisk.hasPartitionTable = true;
        snap.blocks.push_back(bootUsbDisk);

        SUdisksBlock bootUsbPart;
        bootUsbPart.objectPath         = "/org/freedesktop/UDisks2/block_devices/sdc1";
        bootUsbPart.device             = "/dev/sdc1";
        bootUsbPart.drivePath          = bootUsbDrive.objectPath;
        bootUsbPart.partitionTablePath = bootUsbDisk.objectPath;
        bootUsbPart.size               = 8ULL * 1024ULL * 1024ULL * 1024ULL;
        bootUsbPart.mountPoints        = {"/boot"};
        snap.blocks.push_back(bootUsbPart);

        // 4. Read-only SD card (must be rejected with read-only error on resolve).
        SUdisksDrive sdDrive;
        sdDrive.objectPath    = "/org/freedesktop/UDisks2/drives/sd_ro";
        sdDrive.model         = "Locked SD";
        sdDrive.connectionBus = "mmc";
        sdDrive.removable     = true;
        snap.drives.emplace(sdDrive.objectPath, sdDrive);

        SUdisksBlock sdDisk;
        sdDisk.objectPath = "/org/freedesktop/UDisks2/block_devices/mmcblk0";
        sdDisk.device     = "/dev/mmcblk0";
        sdDisk.drivePath  = sdDrive.objectPath;
        sdDisk.size       = 16ULL * 1024ULL * 1024ULL * 1024ULL;
        sdDisk.readOnly   = true;
        snap.blocks.push_back(sdDisk);

        // 5. Loop device and optical drive (must be rejected).
        SUdisksDrive optDrive;
        optDrive.objectPath    = "/org/freedesktop/UDisks2/drives/sr0";
        optDrive.connectionBus = "usb";
        optDrive.removable     = true;
        optDrive.optical       = true;
        snap.drives.emplace(optDrive.objectPath, optDrive);

        SUdisksBlock optBlk;
        optBlk.objectPath = "/org/freedesktop/UDisks2/block_devices/sr0";
        optBlk.device     = "/dev/sr0";
        optBlk.drivePath  = optDrive.objectPath;
        optBlk.size       = 700ULL * 1024ULL * 1024ULL;
        snap.blocks.push_back(optBlk);

        SUdisksBlock loopBlk;
        loopBlk.objectPath = "/org/freedesktop/UDisks2/block_devices/loop0";
        loopBlk.device     = "/dev/loop0";
        loopBlk.size       = 512ULL * 1024ULL * 1024ULL;
        loopBlk.isLoop     = true;
        snap.blocks.push_back(loopBlk);

        return snap;
    }

} // namespace

class CDiskFormatServiceTest : public QObject {
    Q_OBJECT

  private Q_SLOTS:
    void filtersRemovableTargetsSafely();
    void resolvesCleartextAndWholeDiskTargets();
    void validatesFilesystemLabels();
    void validatesFormatRequests();
    void controllerValidatesLabelsAndResetsCleanly();
};

void CDiskFormatServiceTest::filtersRemovableTargetsSafely() {
    const SUdisksSnapshot            snap    = buildMixedSnapshot();
    const std::vector<SFormatTarget> targets = CDiskFormatService::listFormatTargets(snap);

    QCOMPARE(targets.size(), std::size_t{1});
    const SFormatTarget& t = targets.front();
    QCOMPARE(t.device, std::string("/dev/sdb"));
    QCOMPARE(t.displayName, std::string("SanDisk Ultra Fit"));
    QCOMPARE(t.partitionTableType, std::string("gpt"));
    QCOMPARE(t.partitions.size(), std::size_t{2});
    QCOMPARE(t.partitions[0].device, std::string("/dev/sdb1"));
    QCOMPARE(t.partitions[0].label, std::string("DATA"));
    QCOMPARE(t.partitions[1].device, std::string("/dev/sdb2"));
    QVERIFY(t.partitions[1].isEncrypted);
    QVERIFY(!t.partitions[1].isLocked);
    QCOMPARE(t.partitions[1].cleartextDevice, std::string("/dev/dm-0"));
    QCOMPARE(t.partitions[1].label, std::string("VAULT"));
    QCOMPARE(t.unmountDevices.size(), std::size_t{2});
    QCOMPARE(t.lockDevices, (std::vector<std::string>{"/dev/sdb2"}));
}

void CDiskFormatServiceTest::resolvesCleartextAndWholeDiskTargets() {
    const SUdisksSnapshot snap = buildMixedSnapshot();

    // Opening Partition format on an unlocked cleartext /dev/dm-0 resolves to backing /dev/sdb2.
    const auto clearRes = CDiskFormatService::resolveFormatTarget(snap, EFormatScope::Partition, "/dev/dm-0");
    QVERIFY(clearRes.has_value());
    QCOMPARE(clearRes->device, std::string("/dev/sdb2"));
    QVERIFY(clearRes->isPartition);
    QCOMPARE(clearRes->unmountDevices, (std::vector<std::string>{"/dev/dm-0"}));
    QCOMPARE(clearRes->lockDevices, (std::vector<std::string>{"/dev/sdb2"}));

    // Whole-disk format triggered from /dev/sdb1 resolves to parent /dev/sdb with all mounts & locks.
    const auto wholeRes = CDiskFormatService::resolveFormatTarget(snap, EFormatScope::WholeDisk, "/dev/sdb1");
    QVERIFY(wholeRes.has_value());
    QCOMPARE(wholeRes->device, std::string("/dev/sdb"));
    QVERIFY(!wholeRes->isPartition);
    QCOMPARE(wholeRes->unmountDevices.size(), std::size_t{2});
    QCOMPARE(wholeRes->lockDevices, (std::vector<std::string>{"/dev/sdb2"}));

    // Protected/system/read-only/loop devices are rejected.
    QVERIFY(!CDiskFormatService::resolveFormatTarget(snap, EFormatScope::WholeDisk, "/dev/nvme0n1").has_value());
    QVERIFY(!CDiskFormatService::resolveFormatTarget(snap, EFormatScope::WholeDisk, "/dev/sdc").has_value());
    QVERIFY(!CDiskFormatService::resolveFormatTarget(snap, EFormatScope::Partition, "/dev/sdc1").has_value());
    QVERIFY(!CDiskFormatService::resolveFormatTarget(snap, EFormatScope::WholeDisk, "/dev/loop0").has_value());

    const auto roRes = CDiskFormatService::resolveFormatTarget(snap, EFormatScope::WholeDisk, "/dev/mmcblk0");
    QVERIFY(!roRes.has_value());
    QVERIFY(roRes.error().message.find("format.error-read-only") != std::string::npos);
}

void CDiskFormatServiceTest::validatesFilesystemLabels() {
    QVERIFY(CDiskFormatService::validateLabel("ext4", "").has_value());
    QCOMPARE(*CDiskFormatService::validateLabel("ext4", "  Backup 2026  "), std::string("Backup 2026"));
    QVERIFY(!CDiskFormatService::validateLabel("ext4", "12345678901234567").has_value());

    QVERIFY(CDiskFormatService::validateLabel("vfat", "MY_USB_1234").has_value());
    QVERIFY(!CDiskFormatService::validateLabel("vfat", "TOO_LONG_123").has_value());
    QVERIFY(!CDiskFormatService::validateLabel("vfat", "BAD:NAME").has_value());
    QVERIFY(!CDiskFormatService::validateLabel("vfat", "caf\xC3\xA9").has_value());

    QVERIFY(CDiskFormatService::validateLabel("exfat", "Photos 2026").has_value());
    QVERIFY(!CDiskFormatService::validateLabel("exfat", "BAD*NAME").has_value());
    QVERIFY(!CDiskFormatService::validateLabel("exfat", "1234567890123456").has_value());

    QVERIFY(CDiskFormatService::validateLabel("ntfs", "Windows Backup Volume").has_value());
    QVERIFY(!CDiskFormatService::validateLabel("ntfs", std::string(33, 'a')).has_value());

    QVERIFY(CDiskFormatService::validateLabel("btrfs", std::string(64, 'b')).has_value());
    QVERIFY(!CDiskFormatService::validateLabel("btrfs", "bad\nline").has_value());
    QVERIFY(!CDiskFormatService::validateLabel("zfs", "pool").has_value());
}

void CDiskFormatServiceTest::validatesFormatRequests() {
    SFormatRequest req;
    req.targetDevice = "/dev/sdb1";
    req.fsType       = "ext4";
    req.label        = "WORK";
    QVERIFY(CDiskFormatService::validateRequest(req).has_value());

    req.encryptLuks2 = true;
    req.passphrase.clear();
    QVERIFY(!CDiskFormatService::validateRequest(req).has_value());

    req.passphrase = "secret-pass";
    QVERIFY(CDiskFormatService::validateRequest(req).has_value());

    req.fsType = "exfat";
    QVERIFY(!CDiskFormatService::validateRequest(req).has_value());

    req.encryptLuks2 = false;
    req.passphrase.clear();
    QVERIFY(CDiskFormatService::validateRequest(req).has_value());

    req.targetDevice = "/tmp/not-a-block";
    QVERIFY(!CDiskFormatService::validateRequest(req).has_value());
}

void CDiskFormatServiceTest::controllerValidatesLabelsAndResetsCleanly() {
    COperationTracker     tracker;
    CDriveController      drives;
    CDiskFormatController ctrl(&tracker, &drives);

    const QJsonObject     okObj = QJsonDocument::fromJson(ctrl.validateLabel(QStringLiteral("vfat"), QStringLiteral("USB_DISK")).toUtf8()).object();
    QVERIFY(okObj.value(QStringLiteral("valid")).toBool());

    const QJsonObject badObj = QJsonDocument::fromJson(ctrl.validateLabel(QStringLiteral("vfat"), QStringLiteral("WAY_TOO_LONG_LABEL")).toUtf8()).object();
    QVERIFY(!badObj.value(QStringLiteral("valid")).toBool());
    QVERIFY(badObj.value(QStringLiteral("error")).toString().contains(QStringLiteral("format.error-label-too-long")));

    const QJsonObject state = QJsonDocument::fromJson(ctrl.formatStateJson().toUtf8()).object();
    QCOMPARE(state.value(QStringLiteral("phase")).toString(), QStringLiteral("idle"));
    QVERIFY(!state.value(QStringLiteral("active")).toBool());

    ctrl.resetState();
}

QTEST_MAIN(CDiskFormatServiceTest)
#include "TestDiskFormatService.moc"
