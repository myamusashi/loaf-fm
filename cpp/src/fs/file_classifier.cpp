#include "file_classifier.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <flat_map>

namespace loaf {

    std::string CFileClassifier::extension(std::string_view name) {
        const std::size_t dot = name.rfind('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= name.size())
            return {};
        std::string out(name.substr(dot + 1));
        for (char& ch : out)
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return out;
    }

    bool CFileClassifier::isImageExt(std::string_view ext) {
        static constexpr std::array<std::string_view, 32> kExts = {
            "png",  "jpg",  "jpeg", "jpe", "jfif", "webp", "gif", "bmp", "dib", "ico", "svg", "svgz", "kra", "ora", "tiff", "tif",
            "avif", "heic", "heif", "jxl", "xcf",  "psd",  "raw", "cr2", "nef", "dng", "arw", "tga",  "xpm", "pbm", "pgm",  "ppm",
        };
        return ext == "qoi" || std::ranges::find(kExts, ext) != kExts.end();
    }

    bool CFileClassifier::isVideoExt(std::string_view ext) {
        static constexpr std::array<std::string_view, 12> kExts = {
            "mp4", "mkv", "webm", "mov", "avi", "flv", "wmv", "m4v", "mpg", "mpeg", "ogv", "3gp",
        };
        return ext == "ts" || std::ranges::find(kExts, ext) != kExts.end();
    }

    bool CFileClassifier::isAudioExt(std::string_view ext) {
        static constexpr std::array<std::string_view, 11> kExts = {
            "mp3", "flac", "wav", "ogg", "oga", "m4a", "aac", "opus", "wma", "aiff", "ape",
        };
        return std::ranges::find(kExts, ext) != kExts.end();
    }

    SClassifyResult CFileClassifier::classify(std::string_view name, bool isDir) {
        if (isDir)
            return {"folder", "folder", "folder", false};
        const std::string ext = extension(name);
        if (isImageExt(ext))
            return {"file-image", "image-x-generic", "image", true};
        if (isVideoExt(ext))
            return {"file-video", "video-x-generic", "video", true};
        if (isAudioExt(ext))
            return {"file-audio", "audio-x-generic", "audio", false};

        static const std::flat_map<std::string_view, SClassifyResult> kExtMap = {
            {"html", {"file-html", "text-html", "code", false}},
            {"htm", {"file-html", "text-html", "code", false}},
            {"xhtml", {"file-html", "text-html", "code", false}},
            {"css", {"file-css", "text-css", "code", false}},
            {"scss", {"file-css", "text-css", "code", false}},
            {"sass", {"file-css", "text-css", "code", false}},
            {"less", {"file-css", "text-css", "code", false}},
            {"rs", {"file-code", "text-x-script", "code", false}},
            {"nix", {"file-code", "text-x-script", "code", false}},
            {"js", {"file-code", "text-x-script", "code", false}},
            {"mjs", {"file-code", "text-x-script", "code", false}},
            {"jsx", {"file-code", "text-x-script", "code", false}},
            {"tsx", {"file-code", "text-x-script", "code", false}},
            {"py", {"file-code", "text-x-script", "code", false}},
            {"c", {"file-code", "text-x-script", "code", false}},
            {"cc", {"file-code", "text-x-script", "code", false}},
            {"cpp", {"file-code", "text-x-script", "code", false}},
            {"h", {"file-code", "text-x-script", "code", false}},
            {"hpp", {"file-code", "text-x-script", "code", false}},
            {"lua", {"file-code", "text-x-script", "code", false}},
            {"go", {"file-code", "text-x-script", "code", false}},
            {"java", {"file-code", "text-x-script", "code", false}},
            {"kt", {"file-code", "text-x-script", "code", false}},
            {"rb", {"file-code", "text-x-script", "code", false}},
            {"php", {"file-code", "text-x-script", "code", false}},
            {"swift", {"file-code", "text-x-script", "code", false}},
            {"zig", {"file-code", "text-x-script", "code", false}},
            {"qml", {"file-code", "text-x-script", "code", false}},
            {"cs", {"file-code", "text-x-script", "code", false}},
            {"dart", {"file-code", "text-x-script", "code", false}},
            {"hs", {"file-code", "text-x-script", "code", false}},
            {"sh", {"code", "text-x-script", "code", false}},
            {"bash", {"code", "text-x-script", "code", false}},
            {"zsh", {"code", "text-x-script", "code", false}},
            {"fish", {"code", "text-x-script", "code", false}},
            {"zip", {"file-zip", "package-x-generic", "archive", false}},
            {"jar", {"file-zip", "package-x-generic", "archive", false}},
            {"apk", {"file-zip", "package-x-generic", "archive", false}},
            {"tar", {"file-archive", "package-x-generic", "archive", false}},
            {"gz", {"file-archive", "package-x-generic", "archive", false}},
            {"xz", {"file-archive", "package-x-generic", "archive", false}},
            {"zst", {"file-archive", "package-x-generic", "archive", false}},
            {"bz2", {"file-archive", "package-x-generic", "archive", false}},
            {"7z", {"file-archive", "package-x-generic", "archive", false}},
            {"rar", {"file-archive", "package-x-generic", "archive", false}},
            {"tgz", {"file-archive", "package-x-generic", "archive", false}},
            {"txz", {"file-archive", "package-x-generic", "archive", false}},
            {"tbz2", {"file-archive", "package-x-generic", "archive", false}},
            {"cab", {"file-archive", "package-x-generic", "archive", false}},
            {"arj", {"file-archive", "package-x-generic", "archive", false}},
            {"lha", {"file-archive", "package-x-generic", "archive", false}},
            {"lzh", {"file-archive", "package-x-generic", "archive", false}},
            {"cpio", {"file-archive", "package-x-generic", "archive", false}},
            {"iso", {"file-archive", "package-x-generic", "archive", false}},
            {"deb", {"file-archive", "package-x-generic", "archive", false}},
            {"rpm", {"file-archive", "package-x-generic", "archive", false}},
            {"pdf", {"file-pdf", "application-pdf", "document", true}},
            {"epub", {"file-text", "x-office-document", "document", true}},
            {"djvu", {"file-text", "x-office-document", "document", true}},
            {"doc", {"file-text", "x-office-document", "document", true}},
            {"docx", {"file-text", "x-office-document", "document", true}},
            {"odt", {"file-text", "x-office-document", "document", true}},
            {"rtf", {"file-text", "x-office-document", "document", true}},
            {"xls", {"file-text", "x-office-spreadsheet", "document", true}},
            {"xlsx", {"file-text", "x-office-spreadsheet", "document", true}},
            {"ods", {"file-text", "x-office-spreadsheet", "document", true}},
            {"csv", {"file-text", "x-office-spreadsheet", "document", true}},
            {"ppt", {"file-text", "x-office-presentation", "document", true}},
            {"pptx", {"file-text", "x-office-presentation", "document", true}},
            {"odp", {"file-text", "x-office-presentation", "document", true}},
            {"md", {"file-text", "text-x-generic", "text", false}},
            {"txt", {"file-text", "text-x-generic", "text", false}},
            {"json", {"file-text", "text-x-generic", "text", false}},
            {"toml", {"file-text", "text-x-generic", "text", false}},
            {"yaml", {"file-text", "text-x-generic", "text", false}},
            {"yml", {"file-text", "text-x-generic", "text", false}},
            {"log", {"file-text", "text-x-generic", "text", false}},
            {"ini", {"file-text", "text-x-generic", "text", false}},
            {"conf", {"file-text", "text-x-generic", "text", false}},
            {"cfg", {"file-text", "text-x-generic", "text", false}},
            {"xml", {"file-text", "text-x-generic", "text", false}},
            {"ttf", {"file", "font-x-generic", "font", true}},
            {"otf", {"file", "font-x-generic", "font", true}},
            {"woff", {"file", "font-x-generic", "font", true}},
            {"woff2", {"file", "font-x-generic", "font", true}},
            {"desktop", {"file", "application-x-desktop", "application", false}},
            {"appimage", {"file", "application-x-executable", "application", false}},
            {"exe", {"file", "application-x-executable", "application", false}},
            {"msi", {"file", "application-x-executable", "application", false}},
        };

        if (const auto it = kExtMap.find(ext); it != kExtMap.end())
            return it->second;
        return {"file", "text-x-generic", "file", false};
    }

} // namespace loaf
