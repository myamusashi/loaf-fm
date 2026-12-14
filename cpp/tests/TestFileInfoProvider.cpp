#include "../src/desktop/FileInfoProvider.hpp"
#include "../src/desktop/MetadataExtractor.hpp"
#include "../src/desktop/QuickLookProvider.hpp"

#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qtemporarydir.h"
#include "qtest.h"

#include <sys/stat.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

using namespace loaf;

class CFileInfoProviderTest : public QObject {
    Q_OBJECT
  private Q_SLOTS:
    void modes();
    void mountPrefixRespectsPathBoundary();
    void headIsBounded();
    void recursivePermissionsKeepFileExecBits();
    void formatsPermissionsAndParsesExifFields();
    void quickLookKindsFolderDocumentAndLinks();
    void probePathDistinguishesDirsFilesSymlinksAndMissing();
};

void CFileInfoProviderTest::modes() {
    QCOMPARE(CFileInfoProvider::modeString(0755, true, false), std::string("drwxr-xr-x"));
    QCOMPARE(CFileInfoProvider::modeString(0640, false, false), std::string("-rw-r-----"));
}

void CFileInfoProviderTest::mountPrefixRespectsPathBoundary() {
    const std::string mounts = "/dev/sda1 / ext4 rw 0 0\n"
                               "/dev/sdb1 /mnt/a btrfs rw 0 0\n";

    const auto        sibling = CFileInfoProvider::matchMountFromTable("/mnt/ab/file.txt", mounts);
    QVERIFY(sibling.has_value());
    QCOMPARE(std::get<0>(*sibling), std::string("/"));
    QCOMPARE(std::get<1>(*sibling), std::string("ext4"));

    const auto exact = CFileInfoProvider::matchMountFromTable("/mnt/a", mounts);
    QVERIFY(exact.has_value());
    QCOMPARE(std::get<0>(*exact), std::string("/mnt/a"));
    QCOMPARE(std::get<1>(*exact), std::string("btrfs"));

    const auto child = CFileInfoProvider::matchMountFromTable("/mnt/a/sub/file.txt", mounts);
    QVERIFY(child.has_value());
    QCOMPARE(std::get<0>(*child), std::string("/mnt/a"));
}

void CFileInfoProviderTest::headIsBounded() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const auto p = std::filesystem::path(tempDir.path().toStdString()) / "info.txt";
    {
        std::ofstream out(p, std::ios::binary);
        for (int i = 0; i < 200000; ++i)
            out.write("\xC3\xA9", 2);
    }

    const auto res = CQuickLookProvider::readHead(p);
    QVERIFY(res.truncated);
    QVERIFY(!res.looksBinary);
    QVERIFY(res.text.size() <= CQuickLookProvider::kPreviewBytes);
    // Verify valid UTF-8 (no replacement character when decoded by Qt).
    const QString decoded = QString::fromUtf8(res.text.data(), static_cast<qsizetype>(res.text.size()));
    QVERIFY(!decoded.contains(QChar(0xFFFD)));
}

void CFileInfoProviderTest::recursivePermissionsKeepFileExecBits() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const std::filesystem::path d(tempDir.path().toStdString());
    std::filesystem::create_directories(d / "sub");
    {
        std::ofstream(d / "sub/a.txt");
        std::ofstream(d / "sub/run.sh");
    }
    ::chmod((d / "sub/run.sh").c_str(), 0755);

    const auto res = CFileInfoProvider::setPermissions(d, 0750, true);
    QVERIFY(res.has_value());

    const auto modeOf = [&](const std::string& rel) {
        struct stat st{};
        ::stat((d / rel).c_str(), &st);
        return static_cast<std::uint32_t>(st.st_mode) & 0777U;
    };
    QCOMPARE(modeOf("sub"), 0750U);
    QCOMPARE(modeOf("sub/a.txt"), 0640U);
    QCOMPARE(modeOf("sub/run.sh"), 0750U);
}

void CFileInfoProviderTest::formatsPermissionsAndParsesExifFields() {
    QCOMPARE(CMetadataExtractor::formatPermissionBits(0100755), std::string("rwxr-xr-x"));
    QCOMPARE(CMetadataExtractor::formatPermissionBits(0100640), std::string("rw-r-----"));

    const QJsonObject sample = QJsonDocument::fromJson(
                                   R"json({
        "SourceFile": "/tmp/a.jpg",
        "Make": "Canon",
        "Model": "EOS R5",
        "SerialNumber": "042021001234",
        "ISO": 800,
        "FNumber": 2.8,
        "ImageWidth": 8192,
        "ImageHeight": 5464
    })json")
                                   .object();
    const std::unordered_set<std::string> want{
        "camera_make", "camera_model", "camera_id", "iso", "aperture", "dimensions",
    };
    std::unordered_map<std::string, std::string> out;
    CMetadataExtractor::populateFromExifObject(sample, want, out);
    QCOMPARE(out["camera_make"], std::string("Canon"));
    QCOMPARE(out["camera_model"], std::string("EOS R5"));
    QCOMPARE(out["camera_id"], std::string("042021001234"));
    QCOMPARE(out["iso"], std::string("800"));
    QCOMPARE(out["aperture"], std::string("f/2.8"));
    QCOMPARE(out["dimensions"], std::string("8192 x 5464"));
}

void CFileInfoProviderTest::quickLookKindsFolderDocumentAndLinks() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const std::filesystem::path root(tempDir.path().toStdString());
    std::filesystem::create_directories(root / "zeta_dir");
    std::filesystem::create_directories(root / "alpha_dir");
    std::filesystem::create_directories(root / "alpha_dir" / "nested");
    {
        std::ofstream(root / "beta.txt") << "hello";
        std::ofstream(root / "anim.gif", std::ios::binary) << "GIF89a";
        std::ofstream(root / "clip.mp4", std::ios::binary) << "0000";
        std::ofstream(root / "song.m4b", std::ios::binary) << "0000";
        std::ofstream(root / "Makefile") << "all:\n\techo ok\n";
        std::ofstream(root / "note.md") << "# Note\n";
        std::ofstream(root / "doc.pdf", std::ios::binary) << "%PDF-1.4\n"
                                                             "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
                                                             "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
                                                             "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 300] >>\nendobj\n"
                                                             "xref\n0 4\n"
                                                             "0000000000 65535 f \n"
                                                             "0000000009 00000 n \n"
                                                             "0000000058 00000 n \n"
                                                             "0000000115 00000 n \n"
                                                             "trailer\n<< /Size 4 /Root 1 0 R >>\n"
                                                             "startxref\n190\n%%EOF\n";
    }

    const SQuickLook folderQl = CQuickLookProvider::quickLook(root);
    QCOMPARE(folderQl.kind, std::string("folder"));
    QVERIFY(!folderQl.truncated);
    QVERIFY(folderQl.entries.size() >= 8U);
    // Folders sort first case-insensitively and non-recursively.
    QCOMPARE(folderQl.entries[0].name, std::string("alpha_dir"));
    QVERIFY(folderQl.entries[0].isDir);
    QCOMPARE(folderQl.entries[1].name, std::string("zeta_dir"));
    QVERIFY(folderQl.entries[1].isDir);

    const SQuickLook gifQl = CQuickLookProvider::quickLook(root / "anim.gif");
    QCOMPARE(gifQl.kind, std::string("gif"));
    QVERIFY(!gifQl.mediaUrl.empty());

    const SQuickLook videoQl = CQuickLookProvider::quickLook(root / "clip.mp4");
    QCOMPARE(videoQl.kind, std::string("video"));
    QVERIFY(!videoQl.mediaUrl.empty());
    QVERIFY(!videoQl.thumbId.empty());

    const SQuickLook audioQl = CQuickLookProvider::quickLook(root / "song.m4b");
    QCOMPARE(audioQl.kind, std::string("audio"));
    QVERIFY(!audioQl.mediaUrl.empty());

    const SQuickLook pdfQl = CQuickLookProvider::quickLook(root / "doc.pdf");
    QCOMPARE(pdfQl.kind, std::string("document"));
    QCOMPARE(pdfQl.pageCount, 1U);
    QVERIFY(!pdfQl.thumbId.empty());

    const SQuickLook makeQl = CQuickLookProvider::quickLook(root / "Makefile");
    QCOMPARE(makeQl.kind, std::string("text"));
    QCOMPARE(makeQl.language, std::string("shell"));

    QCOMPARE(CQuickLookProvider::previewLanguageName(".gitignore", ""), std::string_view("yaml"));
    QCOMPARE(CQuickLookProvider::previewLanguageName("patch.diff", "diff"), std::string_view("diff"));
    QCOMPARE(CQuickLookProvider::previewLanguageName("boot.asm", "asm"), std::string_view("asm"));
    QCOMPARE(CQuickLookProvider::previewLanguageName("run.pl", "pl"), std::string_view("perl"));
    QCOMPARE(CQuickLookProvider::previewLanguageName("hero.gd", "gd"), std::string_view("python"));

    const std::string resolved = CQuickLookProvider::resolveNoteLink(root / "beta.txt", "note#section");
    QCOMPARE(resolved, (root / "note.md").string());
    const std::string fallback = CQuickLookProvider::resolveNoteLink(root / "beta.txt", "missing");
    QCOMPARE(fallback, (root / "missing.md").string());
}

void CFileInfoProviderTest::probePathDistinguishesDirsFilesSymlinksAndMissing() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const std::filesystem::path root(tempDir.path().toStdString());
    const auto                  subDir  = root / "sub";
    const auto                  file    = subDir / "note.txt";
    const auto                  dirLink = root / "link_to_dir";
    const auto                  broken  = root / "broken_link";
    std::filesystem::create_directories(subDir);
    { std::ofstream(file) << "hello"; }
    std::filesystem::create_symlink(subDir, dirLink);
    std::filesystem::create_symlink(root / "does_not_exist", broken);

    const SPathProbe dirProbe = CFileInfoProvider::probePath(subDir);
    QVERIFY(dirProbe.exists);
    QVERIFY(dirProbe.isDir);
    QCOMPARE(dirProbe.parent, root.string());

    const SPathProbe fileProbe = CFileInfoProvider::probePath(file);
    QVERIFY(fileProbe.exists);
    QVERIFY(!fileProbe.isDir);
    QCOMPARE(fileProbe.parent, subDir.string());

    const SPathProbe linkProbe = CFileInfoProvider::probePath(dirLink);
    QVERIFY(linkProbe.exists);
    QVERIFY(linkProbe.isDir);
    QCOMPARE(linkProbe.parent, root.string());

    const SPathProbe brokenProbe = CFileInfoProvider::probePath(broken);
    QVERIFY(brokenProbe.exists);
    QVERIFY(!brokenProbe.isDir);
    QCOMPARE(brokenProbe.parent, root.string());

    const SPathProbe missingProbe = CFileInfoProvider::probePath(root / "missing");
    QVERIFY(!missingProbe.exists);
    QVERIFY(!missingProbe.isDir);
    QVERIFY(missingProbe.parent.empty());
}

QTEST_MAIN(CFileInfoProviderTest)
#include "TestFileInfoProvider.moc"
