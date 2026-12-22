#include "../src/core/Message.hpp"
#include "../src/utils/ScopedFd.hpp"
#include "../src/desktop/usbflash/Service.hpp"

#include "qcryptographichash.h"
#include "qfile.h"
#include "qprocess.h"
#include "qstandardpaths.h"
#include "qtemporarydir.h"
#include "qtest.h"

#include <fcntl.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace loaf;

namespace {

    SUdisksDrive makeDrive(std::string path, std::string vendor, std::string model, std::string bus, bool removable, bool optical = false) {
        SUdisksDrive d;
        d.objectPath     = std::move(path);
        d.vendor         = std::move(vendor);
        d.model          = std::move(model);
        d.connectionBus  = std::move(bus);
        d.removable      = removable;
        d.mediaRemovable = removable;
        d.ejectable      = removable;
        d.optical        = optical;
        return d;
    }

    SUdisksBlock makeBlock(std::string objPath, std::string device, std::string drivePath, std::uint64_t size) {
        SUdisksBlock b;
        b.objectPath = std::move(objPath);
        b.device     = std::move(device);
        b.drivePath  = std::move(drivePath);
        b.size       = size;
        return b;
    }

    QByteArray makeDeterministicPayload(qsizetype sizeBytes) {
        QByteArray out(sizeBytes, Qt::Uninitialized);
        for (qsizetype i = 0; i < sizeBytes; ++i)
            out[i] = static_cast<char>((i * 31 + (i >> 8) * 17) & 0xff);
        return out;
    }

} // namespace

class CUsbFlashServiceTest : public QObject {
    Q_OBJECT

  private slots:
    void classifiesFlashableImages() {
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/nixos.iso"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/ARCH.ISO"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/rpi.img"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/disk.raw"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/yocto.wic"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/firmware.bin"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/rpi.img.gz"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/fedora.raw.xz"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/debian.iso.zst"));
        QVERIFY(CUsbFlashService::isFlashableImagePath("/tmp/openwrt.img.bz2"));

        QVERIFY(!CUsbFlashService::isFlashableImagePath("/tmp/backup.tar.gz"));
        QVERIFY(!CUsbFlashService::isFlashableImagePath("/tmp/notes.txt.xz"));
        QVERIFY(!CUsbFlashService::isFlashableImagePath("/tmp/archive.zip"));
        QVERIFY(!CUsbFlashService::isFlashableImagePath("/tmp/video.mp4"));
        QVERIFY(!CUsbFlashService::isFlashableImagePath(""));

        QCOMPARE(CUsbFlashService::compressionForPath("/tmp/a.iso"), EImageCompression::None);
        QCOMPARE(CUsbFlashService::compressionForPath("/tmp/a.img.gz"), EImageCompression::Gzip);
        QCOMPARE(CUsbFlashService::compressionForPath("/tmp/a.img.xz"), EImageCompression::Xz);
        QCOMPARE(CUsbFlashService::compressionForPath("/tmp/a.img.zst"), EImageCompression::Zstd);
        QCOMPARE(CUsbFlashService::compressionForPath("/tmp/a.img.bz2"), EImageCompression::Bzip2);
    }

    void filtersRemovableTargetsSafely() {
        SUdisksSnapshot   snap;
        const std::string drvNvme    = "/org/freedesktop/UDisks2/drives/nvme";
        const std::string drvBlank   = "/org/freedesktop/UDisks2/drives/usb_blank";
        const std::string drvMounted = "/org/freedesktop/UDisks2/drives/usb_mounted";
        const std::string drvLiveOs  = "/org/freedesktop/UDisks2/drives/usb_live";
        const std::string drvOptical = "/org/freedesktop/UDisks2/drives/dvd";
        const std::string drvRo      = "/org/freedesktop/UDisks2/drives/sd_ro";
        const std::string drvEmpty   = "/org/freedesktop/UDisks2/drives/sd_empty";

        snap.drives.emplace(drvNvme, makeDrive(drvNvme, "Samsung", "990 PRO", "nvme", false));
        snap.drives.emplace(drvBlank, makeDrive(drvBlank, "SanDisk", "SanDisk Ultra", "usb", true));
        snap.drives.emplace(drvMounted, makeDrive(drvMounted, "Kingston", "DataTraveler", "usb", true));
        snap.drives.emplace(drvLiveOs, makeDrive(drvLiveOs, "Generic", "LiveUSB", "usb", true));
        snap.drives.emplace(drvOptical, makeDrive(drvOptical, "HL-DT-ST", "DVD-RW", "sata", true, true));
        snap.drives.emplace(drvRo, makeDrive(drvRo, "SD", "LockedCard", "mmc", true));
        snap.drives.emplace(drvEmpty, makeDrive(drvEmpty, "Generic", "EmptyReader", "usb", true));

        auto nvme       = makeBlock("/org/freedesktop/UDisks2/block_devices/nvme0n1", "/dev/nvme0n1", drvNvme, 1000000000000ULL);
        nvme.hintSystem = true;
        snap.blocks.push_back(nvme);

        // Blank unformatted USB drive (no partition table, no filesystem).
        snap.blocks.push_back(makeBlock("/org/freedesktop/UDisks2/block_devices/sdb", "/dev/sdb", drvBlank, 16000000000ULL));

        // Partitioned USB drive with one mounted partition and one unlocked LUKS partition.
        auto sdc              = makeBlock("/org/freedesktop/UDisks2/block_devices/sdc", "/dev/sdc", drvMounted, 32000000000ULL);
        sdc.hasPartitionTable = true;
        snap.blocks.push_back(sdc);

        auto sdc1               = makeBlock("/org/freedesktop/UDisks2/block_devices/sdc1", "/dev/sdc1", drvMounted, 16000000000ULL);
        sdc1.partitionTablePath = sdc.objectPath;
        sdc1.hasFilesystem      = true;
        sdc1.idLabel            = "USB_DATA";
        sdc1.mountPoints        = {"/run/media/user/USB_DATA"};
        snap.blocks.push_back(sdc1);

        auto sdc2               = makeBlock("/org/freedesktop/UDisks2/block_devices/sdc2", "/dev/sdc2", drvMounted, 16000000000ULL);
        sdc2.partitionTablePath = sdc.objectPath;
        sdc2.hasEncrypted       = true;
        sdc2.cleartextPath      = "/org/freedesktop/UDisks2/block_devices/dm_0";
        snap.blocks.push_back(sdc2);

        auto dm0              = makeBlock("/org/freedesktop/UDisks2/block_devices/dm_0", "/dev/dm-0", "", 16000000000ULL);
        dm0.cryptoBackingPath = sdc2.objectPath;
        dm0.hasFilesystem     = true;
        dm0.idLabel           = "SECRET";
        dm0.mountPoints       = {"/run/media/user/SECRET"};
        snap.blocks.push_back(dm0);

        // Removable USB that currently hosts the running OS root filesystem: MUST be excluded.
        auto sdd              = makeBlock("/org/freedesktop/UDisks2/block_devices/sdd", "/dev/sdd", drvLiveOs, 64000000000ULL);
        sdd.hasPartitionTable = true;
        snap.blocks.push_back(sdd);
        auto sdd1               = makeBlock("/org/freedesktop/UDisks2/block_devices/sdd1", "/dev/sdd1", drvLiveOs, 64000000000ULL);
        sdd1.partitionTablePath = sdd.objectPath;
        sdd1.hasFilesystem      = true;
        sdd1.mountPoints        = {"/"};
        snap.blocks.push_back(sdd1);

        // Optical, read-only, empty card reader, and loop device: all MUST be excluded.
        snap.blocks.push_back(makeBlock("/org/freedesktop/UDisks2/block_devices/sr0", "/dev/sr0", drvOptical, 4700000000ULL));

        auto mmc     = makeBlock("/org/freedesktop/UDisks2/block_devices/mmcblk0", "/dev/mmcblk0", drvRo, 8000000000ULL);
        mmc.readOnly = true;
        snap.blocks.push_back(mmc);

        snap.blocks.push_back(makeBlock("/org/freedesktop/UDisks2/block_devices/sde", "/dev/sde", drvEmpty, 0));

        auto loop   = makeBlock("/org/freedesktop/UDisks2/block_devices/loop0", "/dev/loop0", "", 2000000000ULL);
        loop.isLoop = true;
        snap.blocks.push_back(loop);

        const auto targets = CUsbFlashService::listFlashTargets(snap);
        QCOMPARE(targets.size(), std::size_t{2});

        QCOMPARE(targets[0].device, std::string("/dev/sdb"));
        QCOMPARE(targets[0].displayName, std::string("SanDisk Ultra"));
        QVERIFY(targets[0].mountedPartitions.empty());
        QVERIFY(targets[0].unmountDevices.empty());
        QVERIFY(targets[0].lockDevices.empty());

        QCOMPARE(targets[1].device, std::string("/dev/sdc"));
        QCOMPARE(targets[1].displayName, std::string("Kingston DataTraveler"));
        QCOMPARE(targets[1].unmountDevices.size(), std::size_t{2});
        // Unlocked cleartext device must be unmounted before locking its backing partition.
        QCOMPARE(targets[1].unmountDevices[0], std::string("/dev/dm-0"));
        QCOMPARE(targets[1].unmountDevices[1], std::string("/dev/sdc1"));
        QCOMPARE(targets[1].lockDevices.size(), std::size_t{1});
        QCOMPARE(targets[1].lockDevices[0], std::string("/dev/sdc2"));
    }

    void flashesRawImageAndVerifiesSha256() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString    imgPath  = dir.filePath(QStringLiteral("test.img"));
        const QString    destPath = dir.filePath(QStringLiteral("usb_block.bin"));
        const QByteArray payload  = makeDeterministicPayload(2 * 1024 * 1024 + 137);
        {
            QFile img(imgPath);
            QVERIFY(img.open(QIODevice::WriteOnly));
            QCOMPARE(img.write(payload), payload.size());
        }

        CScopedFd destFd(::open(destPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        QVERIFY(destFd.isValid());

        std::vector<EFlashPhase> phases;
        SFlashRequest            req{
                       .imagePath    = imgPath.toStdString(),
                       .targetDevice = "/dev/sdb",
                       .verify       = true,
                       .ejectAfter   = false,
        };
        const auto cancelFlag = std::make_shared<std::atomic<bool>>(false);
        const auto res        = CUsbFlashService::flashToFd(req, destFd.get(), 8ULL * 1024ULL * 1024ULL, cancelFlag, [&](const SFlashProgress& p) {
            if (phases.empty() || phases.back() != p.phase)
                phases.push_back(p.phase);
        });
        QVERIFY2(res.has_value(), res.has_value() ? "" : res.error().message.c_str());
        QCOMPARE(res->bytesWritten, static_cast<std::uint64_t>(payload.size()));
        QVERIFY(res->verified);

        const QString expectedSha = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
        QCOMPARE(QString::fromStdString(res->sha256Hex), expectedSha);

        QVERIFY(std::ranges::find(phases, EFlashPhase::Writing) != phases.end());
        QVERIFY(std::ranges::find(phases, EFlashPhase::Syncing) != phases.end());
        QVERIFY(std::ranges::find(phases, EFlashPhase::Verifying) != phases.end());

        destFd.reset();
        QFile written(destPath);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(written.readAll(), payload);
    }

    void flashesCompressedGzipImageAndVerifies() {
        const QString gzipExe = QStandardPaths::findExecutable(QStringLiteral("gzip"));
        if (gzipExe.isEmpty())
            QSKIP("gzip executable not available in PATH");

        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString    rawPath  = dir.filePath(QStringLiteral("disk.img"));
        const QString    gzPath   = dir.filePath(QStringLiteral("disk.img.gz"));
        const QString    destPath = dir.filePath(QStringLiteral("usb_block.bin"));
        const QByteArray payload  = makeDeterministicPayload(1500 * 1024);
        {
            QFile raw(rawPath);
            QVERIFY(raw.open(QIODevice::WriteOnly));
            QCOMPARE(raw.write(payload), payload.size());
        }

        QProcess proc;
        proc.start(gzipExe, {QStringLiteral("-c"), rawPath});
        QVERIFY(proc.waitForFinished(10000));
        QCOMPARE(proc.exitCode(), 0);
        {
            QFile gz(gzPath);
            QVERIFY(gz.open(QIODevice::WriteOnly));
            const QByteArray compressed = proc.readAllStandardOutput();
            QCOMPARE(gz.write(compressed), compressed.size());
        }

        CScopedFd destFd(::open(destPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        QVERIFY(destFd.isValid());

        SFlashRequest req{
            .imagePath    = gzPath.toStdString(),
            .targetDevice = "/dev/sdb",
            .verify       = true,
            .ejectAfter   = false,
        };
        const auto cancelFlag = std::make_shared<std::atomic<bool>>(false);
        const auto res        = CUsbFlashService::flashToFd(req, destFd.get(), 4ULL * 1024ULL * 1024ULL, cancelFlag, {});
        QVERIFY2(res.has_value(), res.has_value() ? "" : res.error().message.c_str());
        QCOMPARE(res->bytesWritten, static_cast<std::uint64_t>(payload.size()));
        QVERIFY(res->verified);

        destFd.reset();
        QFile written(destPath);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(written.readAll(), payload);
    }

    void rejectsOversizedRawAndCompressedImages() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString    imgPath  = dir.filePath(QStringLiteral("big.img"));
        const QString    destPath = dir.filePath(QStringLiteral("tiny_usb.bin"));
        const QByteArray payload(512 * 1024, 'A');
        {
            QFile f(imgPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(payload), payload.size());
        }

        CScopedFd destFd(::open(destPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        QVERIFY(destFd.isValid());

        SFlashRequest req{.imagePath = imgPath.toStdString(), .targetDevice = "/dev/sdb", .verify = false, .ejectAfter = false};
        const auto    cancelFlag = std::make_shared<std::atomic<bool>>(false);
        const auto    rawRes     = CUsbFlashService::flashToFd(req, destFd.get(), 64ULL * 1024ULL, cancelFlag, {});
        QVERIFY(!rawRes.has_value());
        QCOMPARE(rawRes.error().code, EErrorCode::InvalidArgument);
        QVERIFY(rawRes.error().message.find("flash.error-image-too-large") != std::string::npos);

        const QString gzipExe = QStandardPaths::findExecutable(QStringLiteral("gzip"));
        if (!gzipExe.isEmpty()) {
            const QString gzPath = dir.filePath(QStringLiteral("big.img.gz"));
            QProcess      proc;
            proc.start(gzipExe, {QStringLiteral("-c"), imgPath});
            QVERIFY(proc.waitForFinished(10000));
            QCOMPARE(proc.exitCode(), 0);
            QFile gz(gzPath);
            QVERIFY(gz.open(QIODevice::WriteOnly));
            gz.write(proc.readAllStandardOutput());
            gz.close();

            req.imagePath    = gzPath.toStdString();
            const auto gzRes = CUsbFlashService::flashToFd(req, destFd.get(), 64ULL * 1024ULL, cancelFlag, {});
            QVERIFY(!gzRes.has_value());
            QCOMPARE(gzRes.error().code, EErrorCode::InvalidArgument);
            QVERIFY(gzRes.error().message.find("flash.error-image-too-large") != std::string::npos);
        }
    }

    void handlesCancellationPromptly() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString imgPath  = dir.filePath(QStringLiteral("cancel.img"));
        const QString destPath = dir.filePath(QStringLiteral("cancel_usb.bin"));
        {
            QFile f(imgPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(makeDeterministicPayload(2 * 1024 * 1024));
        }

        CScopedFd destFd(::open(destPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        QVERIFY(destFd.isValid());

        auto          cancelFlag = std::make_shared<std::atomic<bool>>(true);
        SFlashRequest req{.imagePath = imgPath.toStdString(), .targetDevice = "/dev/sdb", .verify = true, .ejectAfter = false};
        const auto    res = CUsbFlashService::flashToFd(req, destFd.get(), 8ULL * 1024ULL * 1024ULL, cancelFlag, {});
        QVERIFY(!res.has_value());
        QCOMPARE(res.error().code, EErrorCode::Cancelled);
    }

    void rejectsEmptyAndMissingImages() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const auto missingInfo = CUsbFlashService::probeImage(dir.filePath(QStringLiteral("nope.iso")).toStdString());
        QVERIFY(!missingInfo.valid);
        QVERIFY(missingInfo.errorJson.find("flash.error-image-not-found") != std::string::npos);

        const QString emptyPath = dir.filePath(QStringLiteral("empty.img"));
        {
            QFile f(emptyPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        const auto emptyInfo = CUsbFlashService::probeImage(emptyPath.toStdString());
        QVERIFY(!emptyInfo.valid);
        QVERIFY(emptyInfo.errorJson.find("flash.error-empty-image") != std::string::npos);
    }

    void detectsVerificationMismatch() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString    imgPath  = dir.filePath(QStringLiteral("verify.img"));
        const QString    destPath = dir.filePath(QStringLiteral("corrupt_usb.bin"));
        const QByteArray payload  = makeDeterministicPayload(256 * 1024);
        {
            QFile f(imgPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(payload), payload.size());
        }

        CScopedFd destFd(::open(destPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        QVERIFY(destFd.isValid());

        auto          cancelFlag = std::make_shared<std::atomic<bool>>(false);
        SFlashRequest req{.imagePath = imgPath.toStdString(), .targetDevice = "/dev/sdb", .verify = true, .ejectAfter = false};
        // Simulate hardware write corruption right before verification reads back.
        const auto res = CUsbFlashService::flashToFd(req, destFd.get(), 4ULL * 1024ULL * 1024ULL, cancelFlag, [&](const SFlashProgress& p) {
            if (p.phase == EFlashPhase::Syncing) {
                const char flipped = static_cast<char>(payload[0] ^ 0xFF);
                (void)::pwrite(destFd.get(), &flipped, 1, 0);
            }
        });
        QVERIFY(!res.has_value());
        QCOMPARE(res.error().code, EErrorCode::IoError);
        QVERIFY(res.error().message.find("flash.error-verify-mismatch") != std::string::npos);
    }
};

QTEST_GUILESS_MAIN(CUsbFlashServiceTest)
#include "TestUsbFlashService.moc"
