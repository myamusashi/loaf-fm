#include "Classifier.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace loaf {

    namespace {

        [[nodiscard]] constexpr char toAsciiLower(char c) noexcept {
            const auto uc = static_cast<unsigned char>(c);
            return (uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc + ('a' - 'A')) : c;
        }

        template <std::size_t N>
        consteval std::array<std::string_view, N> sortStrings(std::array<std::string_view, N> arr) {
            std::ranges::sort(arr);
            return arr;
        }

        template <std::size_t N>
        consteval std::array<std::pair<std::string_view, SClassifyResult>, N> sortClassifyTable(std::array<std::pair<std::string_view, SClassifyResult>, N> arr) {
            std::ranges::sort(arr, [](const auto& a, const auto& b) { return a.first < b.first; });
            return arr;
        }

        inline constexpr auto            kImageExts = sortStrings(std::array<std::string_view, 40>{
            "png", "jpg", "jpeg", "jpe", "jfif", "webp", "gif", "bmp", "dib", "ico", "svg", "svgz", "kra", "krz", "ora", "tiff",    "tif",      "avif",  "heic", "heif",
            "jxl", "xcf", "psd",  "psb", "raw",  "cr2",  "nef", "dng", "arw", "tga", "xpm", "pbm",  "pgm", "ppm", "qoi", "afphoto", "afdesign", "afpub", "clip", "pdn",
        });

        inline constexpr auto            kVideoExts = sortStrings(std::array<std::string_view, 13>{
            "mp4",
            "mkv",
            "webm",
            "mov",
            "avi",
            "flv",
            "wmv",
            "m4v",
            "mpg",
            "mpeg",
            "ogv",
            "3gp",
            "ts",
        });

        inline constexpr auto            kAudioExts = sortStrings(std::array<std::string_view, 12>{
            "mp3",
            "flac",
            "wav",
            "ogg",
            "oga",
            "m4a",
            "m4b",
            "aac",
            "opus",
            "wma",
            "aiff",
            "ape",
        });

        inline constexpr SClassifyResult kImageResult{"file-image", "image-x-generic", "image", true};
        inline constexpr SClassifyResult kVideoResult{"file-video", "video-x-generic", "video", true};
        inline constexpr SClassifyResult kAudioResult{"file-audio", "audio-x-generic", "audio", false};
        inline constexpr SClassifyResult kHtmlResult{"file-html", "text-html", "code", false};
        inline constexpr SClassifyResult kCssResult{"file-css", "text-css", "code", false};
        inline constexpr SClassifyResult kCodeResult{"file-code", "text-x-script", "code", false};
        inline constexpr SClassifyResult kShellResult{"code", "text-x-script", "code", false};
        inline constexpr SClassifyResult kZipResult{"file-zip", "package-x-generic", "archive", false};
        inline constexpr SClassifyResult kArchiveResult{"file-archive", "package-x-generic", "archive", false};
        inline constexpr SClassifyResult kDiskImageResult{"disc", "media-optical", "disk-image", false};
        inline constexpr SClassifyResult kPdfResult{"file-pdf", "application-pdf", "document", true};
        inline constexpr SClassifyResult kDocResult{"file-text", "x-office-document", "document", true};
        inline constexpr SClassifyResult kSheetResult{"file-text", "x-office-spreadsheet", "document", true};
        inline constexpr SClassifyResult kPresResult{"file-text", "x-office-presentation", "document", true};
        inline constexpr SClassifyResult kTextResult{"file-text", "text-x-generic", "text", false};
        inline constexpr SClassifyResult kFontResult{"file", "font-x-generic", "font", true};
        inline constexpr SClassifyResult kDesktopResult{"file", "application-x-desktop", "application", false};
        inline constexpr SClassifyResult kAppResult{"file", "application-x-executable", "application", false};

        inline constexpr auto            kClassifyTable = sortClassifyTable(std::array<std::pair<std::string_view, SClassifyResult>, 170>{{
            // Images
            {"png", kImageResult},
            {"jpg", kImageResult},
            {"jpeg", kImageResult},
            {"jpe", kImageResult},
            {"jfif", kImageResult},
            {"webp", kImageResult},
            {"gif", kImageResult},
            {"bmp", kImageResult},
            {"dib", kImageResult},
            {"ico", kImageResult},
            {"svg", kImageResult},
            {"svgz", kImageResult},
            {"kra", kImageResult},
            {"krz", kImageResult},
            {"ora", kImageResult},
            {"tiff", kImageResult},
            {"tif", kImageResult},
            {"avif", kImageResult},
            {"heic", kImageResult},
            {"heif", kImageResult},
            {"jxl", kImageResult},
            {"xcf", kImageResult},
            {"psd", kImageResult},
            {"psb", kImageResult},
            {"afphoto", kImageResult},
            {"afdesign", kImageResult},
            {"afpub", kImageResult},
            {"clip", kImageResult},
            {"pdn", kImageResult},
            {"raw", kImageResult},
            {"cr2", kImageResult},
            {"nef", kImageResult},
            {"dng", kImageResult},
            {"arw", kImageResult},
            {"tga", kImageResult},
            {"xpm", kImageResult},
            {"pbm", kImageResult},
            {"pgm", kImageResult},
            {"ppm", kImageResult},
            {"qoi", kImageResult},
            // Videos
            {"mp4", kVideoResult},
            {"mkv", kVideoResult},
            {"webm", kVideoResult},
            {"mov", kVideoResult},
            {"avi", kVideoResult},
            {"flv", kVideoResult},
            {"wmv", kVideoResult},
            {"m4v", kVideoResult},
            {"mpg", kVideoResult},
            {"mpeg", kVideoResult},
            {"ogv", kVideoResult},
            {"3gp", kVideoResult},
            {"ts", kVideoResult},
            // Audio
            {"mp3", kAudioResult},
            {"flac", kAudioResult},
            {"wav", kAudioResult},
            {"ogg", kAudioResult},
            {"oga", kAudioResult},
            {"m4a", kAudioResult},
            {"m4b", kAudioResult},
            {"aac", kAudioResult},
            {"opus", kAudioResult},
            {"wma", kAudioResult},
            {"aiff", kAudioResult},
            {"ape", kAudioResult},
            // Web & Code
            {"html", kHtmlResult},
            {"htm", kHtmlResult},
            {"xhtml", kHtmlResult},
            {"css", kCssResult},
            {"scss", kCssResult},
            {"sass", kCssResult},
            {"less", kCssResult},
            {"rs", kCodeResult},
            {"nix", kCodeResult},
            {"js", kCodeResult},
            {"mjs", kCodeResult},
            {"jsx", kCodeResult},
            {"tsx", kCodeResult},
            {"py", kCodeResult},
            {"c", kCodeResult},
            {"cc", kCodeResult},
            {"cpp", kCodeResult},
            {"h", kCodeResult},
            {"hpp", kCodeResult},
            {"lua", kCodeResult},
            {"go", kCodeResult},
            {"java", kCodeResult},
            {"kt", kCodeResult},
            {"rb", kCodeResult},
            {"php", kCodeResult},
            {"swift", kCodeResult},
            {"zig", kCodeResult},
            {"qml", kCodeResult},
            {"cs", kCodeResult},
            {"dart", kCodeResult},
            {"hs", kCodeResult},
            {"sh", kShellResult},
            {"bash", kShellResult},
            {"zsh", kShellResult},
            {"fish", kShellResult},
            // Archives
            {"zip", kZipResult},
            {"jar", kZipResult},
            {"apk", kZipResult},
            {"tar", kArchiveResult},
            {"gz", kArchiveResult},
            {"xz", kArchiveResult},
            {"zst", kArchiveResult},
            {"bz2", kArchiveResult},
            {"7z", kArchiveResult},
            {"rar", kArchiveResult},
            {"tgz", kArchiveResult},
            {"txz", kArchiveResult},
            {"tbz2", kArchiveResult},
            {"cab", kArchiveResult},
            {"arj", kArchiveResult},
            {"lha", kArchiveResult},
            {"lzh", kArchiveResult},
            {"cpio", kArchiveResult},
            {"iso", kArchiveResult},
            {"deb", kArchiveResult},
            {"rpm", kArchiveResult},
            // Disk images
            {"img", kDiskImageResult},
            {"raw", kDiskImageResult},
            {"udf", kDiskImageResult},
            {"squashfs", kDiskImageResult},
            {"sfs", kDiskImageResult},
            {"erofs", kDiskImageResult},
            {"dmg", kDiskImageResult},
            {"ext2", kDiskImageResult},
            {"ext3", kDiskImageResult},
            {"ext4", kDiskImageResult},
            {"vfat", kDiskImageResult},
            {"fat", kDiskImageResult},
            {"exfat", kDiskImageResult},
            {"ntfs", kDiskImageResult},
            {"btrfs", kDiskImageResult},
            {"xfs", kDiskImageResult},
            // Documents
            {"pdf", kPdfResult},
            {"epub", kDocResult},
            {"djvu", kDocResult},
            {"doc", kDocResult},
            {"docx", kDocResult},
            {"odt", kDocResult},
            {"rtf", kDocResult},
            {"xls", kSheetResult},
            {"xlsx", kSheetResult},
            {"ods", kSheetResult},
            {"csv", kSheetResult},
            {"ppt", kPresResult},
            {"pptx", kPresResult},
            {"odp", kPresResult},
            // Text
            {"md", kTextResult},
            {"txt", kTextResult},
            {"json", kTextResult},
            {"toml", kTextResult},
            {"yaml", kTextResult},
            {"yml", kTextResult},
            {"log", kTextResult},
            {"ini", kTextResult},
            {"conf", kTextResult},
            {"cfg", kTextResult},
            {"xml", kTextResult},
            // Fonts
            {"ttf", kFontResult},
            {"otf", kFontResult},
            {"woff", kFontResult},
            {"woff2", kFontResult},
            // Applications
            {"desktop", kDesktopResult},
            {"appimage", kAppResult},
            {"exe", kAppResult},
            {"msi", kAppResult},
        }});

        [[nodiscard]] SClassifyResult    lookupByExt(std::string_view ext) noexcept {
            const auto it = std::ranges::lower_bound(kClassifyTable, ext, {}, &std::pair<std::string_view, SClassifyResult>::first);
            if (it != kClassifyTable.end() && it->first == ext)
                return it->second;
            return {"file", "text-x-generic", "file", false};
        }

    } // namespace

    std::string CFileClassifier::extension(std::string_view name) {
        const std::size_t dot = name.rfind('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= name.size())
            return {};
        const std::string_view raw = name.substr(dot + 1);
        std::string            out;
        out.resize(raw.size());
        for (std::size_t i = 0; i < raw.size(); ++i)
            out[i] = toAsciiLower(raw[i]);
        return out;
    }

    bool CFileClassifier::isImageExt(std::string_view ext) {
        return std::ranges::binary_search(kImageExts, ext);
    }

    bool CFileClassifier::isVideoExt(std::string_view ext) {
        return std::ranges::binary_search(kVideoExts, ext);
    }

    bool CFileClassifier::isAudioExt(std::string_view ext) {
        return std::ranges::binary_search(kAudioExts, ext);
    }

    SClassifyResult CFileClassifier::classify(std::string_view name, bool isDir) {
        if (isDir)
            return {"folder", "folder", "folder", false};
        const std::size_t dot = name.rfind('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= name.size())
            return {"file", "text-x-generic", "file", false};

        const std::string_view raw = name.substr(dot + 1);
        if (raw.size() <= 16) {
            std::array<char, 16> buf{};
            for (std::size_t i = 0; i < raw.size(); ++i)
                buf[i] = toAsciiLower(raw[i]);
            return lookupByExt(std::string_view(buf.data(), raw.size()));
        }
        return {"file", "text-x-generic", "file", false};
    }

} // namespace loaf
