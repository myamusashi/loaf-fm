#include "QuickLookProvider.hpp"

#include "../core/Message.hpp"
#include "../utils/UriUtil.hpp"
#include "../core/Util.hpp"
#include "../fs/archive/Service.hpp"
#include "../fs/file/Classifier.hpp"
#include "AudioMetadataReader.hpp"
#include "LayeredImageExtractor.hpp"
#include "mupdf/Document.hpp"

#include "qmimedatabase.h"
#include "qstring.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <utility>
#include <vector>

namespace loaf {
    namespace {

        // Trim trailing incomplete UTF-8 sequence if buffer was cut mid-character.
        std::size_t validUtf8PrefixLength(std::string_view bytes) {
            if (bytes.empty())
                return 0;
            std::size_t end  = bytes.size();
            std::size_t back = 0;
            while (back < 3 && end > 0 && (static_cast<unsigned char>(bytes[end - 1]) & 0xC0U) == 0x80U) {
                --end;
                ++back;
            }
            if (end == 0)
                return bytes.size();
            const auto  lead     = static_cast<unsigned char>(bytes[end - 1]);
            std::size_t expected = 1;
            if ((lead & 0x80U) == 0x00U)
                expected = 1;
            else if ((lead & 0xE0U) == 0xC0U)
                expected = 2;
            else if ((lead & 0xF0U) == 0xE0U)
                expected = 3;
            else if ((lead & 0xF8U) == 0xF0U)
                expected = 4;
            else
                return bytes.size();

            const std::size_t available = bytes.size() - (end - 1);
            if (available < expected)
                return end - 1;
            return bytes.size();
        }

        struct SLangEntry {
            std::string_view key;
            std::string_view lang;
        };

        consteval auto buildPreviewLangTable() {
            auto table = std::to_array<SLangEntry>({
                {"md", "markdown"},
                {"markdown", "markdown"},
                {"mdown", "markdown"},
                {"mkd", "markdown"},
                {"mkdn", "markdown"},
                {"mdwn", "markdown"},
                {"mdx", "markdown"},
                {"rmd", "markdown"},
                {"qmd", "markdown"},
                {"rs", "rust"},
                {"py", "python"},
                {"pyw", "python"},
                {"gd", "python"},
                {"js", "javascript"},
                {"mjs", "javascript"},
                {"cjs", "javascript"},
                {"jsx", "javascript"},
                {"ts", "typescript"},
                {"tsx", "typescript"},
                {"c", "c"},
                {"h", "c"},
                {"cpp", "cpp"},
                {"cc", "cpp"},
                {"cxx", "cpp"},
                {"hpp", "cpp"},
                {"hh", "cpp"},
                {"hxx", "cpp"},
                {"java", "java"},
                {"kt", "java"},
                {"kts", "java"},
                {"scala", "java"},
                {"groovy", "java"},
                {"gradle", "java"},
                {"go", "go"},
                {"sh", "shell"},
                {"bash", "shell"},
                {"zsh", "shell"},
                {"fish", "shell"},
                {"nu", "shell"},
                {"ps1", "shell"},
                {"bat", "shell"},
                {"cmd", "shell"},
                {"nix", "nix"},
                {"lua", "lua"},
                {"sql", "sql"},
                {"pl", "perl"},
                {"pm", "perl"},
                {"asm", "asm"},
                {"s", "asm"},
                {"diff", "diff"},
                {"patch", "diff"},
                {"prisma", "c_like"},
                {"html", "markup"},
                {"htm", "markup"},
                {"xml", "markup"},
                {"svg", "markup"},
                {"qml", "markup"},
                {"xhtml", "markup"},
                {"vue", "markup"},
                {"svelte", "markup"},
                {"astro", "markup"},
                {"css", "css"},
                {"scss", "css"},
                {"sass", "css"},
                {"less", "css"},
                {"json", "json"},
                {"json5", "json"},
                {"jsonc", "json"},
                {"yaml", "yaml"},
                {"yml", "yaml"},
                {"toml", "yaml"},
                {"ini", "yaml"},
                {"conf", "yaml"},
                {"cfg", "yaml"},
                {"properties", "yaml"},
                {"env", "yaml"},
                {"rb", "ruby"},
                {"php", "c_like"},
                {"swift", "c_like"},
                {"hs", "c_like"},
                {"ml", "c_like"},
                {"ex", "c_like"},
                {"exs", "c_like"},
                {"erl", "c_like"},
                {"clj", "c_like"},
                {"zig", "c_like"},
                {"dart", "c_like"},
                {"r", "c_like"},
                {"jl", "c_like"},
                {"cs", "c_like"},
                {"fs", "c_like"},
                {"nim", "c_like"},
                {"cr", "c_like"},
                {"v", "c_like"},
                {"d", "c_like"},
                {"elm", "c_like"},
                {"purs", "c_like"},
                {"sol", "c_like"},
                {"proto", "c_like"},
                {"graphql", "c_like"},
                {"gql", "c_like"},
                {"tf", "c_like"},
                {"hcl", "c_like"},
                {"glsl", "c_like"},
                {"vert", "c_like"},
                {"frag", "c_like"},
                {"wgsl", "c_like"},
                {"cmake", "c_like"},
                {"make", "c_like"},
                {"meson", "c_like"},
            });
            std::ranges::sort(table, {}, &SLangEntry::key);
            return table;
        }

        consteval auto buildFilenameLangTable() {
            auto table = std::to_array<SLangEntry>({
                {"makefile", "shell"},
                {"gnumakefile", "shell"},
                {"dockerfile", "shell"},
                {"justfile", "shell"},
                {"cmakelists.txt", "shell"},
                {"vagrantfile", "shell"},
                {".bashrc", "shell"},
                {".zshrc", "shell"},
                {".bash_profile", "shell"},
                {".profile", "shell"},
                {".zprofile", "shell"},
                {".env", "shell"},
                {".env.local", "shell"},
                {".gitignore", "yaml"},
                {".gitattributes", "yaml"},
                {".editorconfig", "yaml"},
                {".npmrc", "yaml"},
            });
            std::ranges::sort(table, {}, &SLangEntry::key);
            return table;
        }

        constexpr auto kPreviewLangTable  = buildPreviewLangTable();
        constexpr auto kFilenameLangTable = buildFilenameLangTable();

        bool           hasAsciiExtension(std::string_view name) {
            const std::size_t dot = name.rfind('.');
            if (dot == std::string_view::npos || dot == 0 || dot + 1 >= name.size())
                return false;
            for (const char c : name.substr(dot + 1)) {
                if (!std::isalnum(static_cast<unsigned char>(c)))
                    return false;
            }
            return true;
        }

        SQuickLook buildFolderQuickLook(const std::filesystem::path& path, SQuickLook q) {
            q.kind = "folder";
            std::vector<SQuickLookEntry> items;
            std::error_code              ec;
            auto                         it = std::filesystem::directory_iterator(path, ec);
            while (!ec && it != std::filesystem::directory_iterator{}) {
                const std::filesystem::path entryPath = it->path();
                const std::string           entryName = entryPath.filename().string();
                struct stat                 est{};
                const bool                  hasMeta    = ::lstat(entryPath.c_str(), &est) == 0;
                const bool                  isDir      = hasMeta && S_ISDIR(est.st_mode);
                const auto                  classified = CFileClassifier::classify(entryName, isDir);
                const std::string           ext        = isDir ? std::string{} : CFileClassifier::extension(entryName);

                SQuickLookEntry             item;
                item.name  = entryName;
                item.path  = entryPath.string();
                item.isDir = isDir;
                item.icon  = std::string(classified.icon);
                if (!isDir && (CFileClassifier::isImageExt(ext) || classified.thumbable)) {
                    const std::int64_t mtime = hasMeta ? static_cast<std::int64_t>(est.st_mtim.tv_sec) : 0;
                    item.thumbId             = std::format("{}-{}", hexEncode(item.path), mtime);
                    if (CFileClassifier::isImageExt(ext) && !CLayeredImageExtractor::isLayeredExt(ext))
                        item.imageUrl = "file://" + encodeFilePath(entryPath);
                }
                items.push_back(std::move(item));
                it.increment(ec);
            }

            std::ranges::sort(items, [](const SQuickLookEntry& a, const SQuickLookEntry& b) {
                if (a.isDir != b.isDir)
                    return a.isDir > b.isDir;
                return toLowerCopy(a.name) < toLowerCopy(b.name);
            });

            const std::size_t total = items.size();
            if (total > CQuickLookProvider::kMaxFolderEntries) {
                items.resize(CQuickLookProvider::kMaxFolderEntries);
                q.truncated = true;
            }
            q.note    = SMessage::key(EMessageKey::InfoFolderItems).count(total).toJsonString();
            q.entries = std::move(items);
            return q;
        }

        SQuickLook buildArchiveQuickLook(const std::filesystem::path& path, SQuickLook q) {
            q.kind            = "archive";
            const auto listed = CArchiveService::list(path, "");
            if (listed) {
                std::size_t total = 0;
                for (const auto& e : *listed) {
                    if (!e.isDir)
                        ++total;
                }
                std::vector<std::string> lines;
                const std::size_t        cap = std::min<std::size_t>(listed->size(), 400);
                lines.reserve(cap);
                for (std::size_t i = 0; i < cap; ++i) {
                    const auto& e = (*listed)[i];
                    if (e.isDir)
                        lines.push_back(e.path + "/");
                    else
                        lines.push_back(std::format("{}  ({})", e.path, formatSize(e.size)));
                }
                std::ranges::sort(lines);
                for (std::size_t i = 0; i < lines.size(); ++i) {
                    if (i > 0)
                        q.text.push_back('\n');
                    q.text += lines[i];
                }
                q.truncated = listed->size() > 400;
                q.note      = SMessage::key(EMessageKey::InfoArchiveFiles).count(total).toJsonString();
            } else if (listed.error().code == EErrorCode::NeedPassword) {
                q.note = SMessage::key(EMessageKey::InfoEncryptedArchive).toJsonString();
            } else {
                q.note = listed.error().message;
            }
            return q;
        }

    } // namespace

    std::string_view CQuickLookProvider::previewLanguage(std::string_view ext) {
        const auto it = std::ranges::lower_bound(kPreviewLangTable, ext, {}, &SLangEntry::key);
        if (it != kPreviewLangTable.end() && it->key == ext)
            return it->lang;
        return "text";
    }

    std::string_view CQuickLookProvider::previewLanguageName(std::string_view name, std::string_view ext) {
        const std::string_view byExt = previewLanguage(ext);
        if (byExt != "text")
            return byExt;
        const std::string lower = toLowerCopy(name);
        const auto        it    = std::ranges::lower_bound(kFilenameLangTable, std::string_view(lower), {}, &SLangEntry::key);
        if (it != kFilenameLangTable.end() && it->key == lower)
            return it->lang;
        return "text";
    }

    SReadHeadResult CQuickLookProvider::readHead(const std::filesystem::path& path) {
        CScopedFd fd(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC));
        if (!fd.isValid())
            return {};
        struct stat st{};
        if (::fstat(fd.get(), &st) != 0 || !S_ISREG(st.st_mode))
            return {};
        const std::uint64_t len    = st.st_size > 0 ? static_cast<std::uint64_t>(st.st_size) : 0ULL;
        const std::size_t   toRead = static_cast<std::size_t>(std::min<std::uint64_t>(kPreviewBytes, len > 0 ? len : kPreviewBytes));

        std::string         buf(toRead, '\0');
        std::size_t         totalRead = 0;
        while (totalRead < toRead) {
            const ssize_t n = ::read(fd.get(), buf.data() + totalRead, toRead - totalRead);
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                break;
            }
            if (n == 0)
                break;
            totalRead += static_cast<std::size_t>(n);
        }
        buf.resize(totalRead);
        const bool        truncated = len > kPreviewBytes;

        const std::size_t checkLen = std::min<std::size_t>(buf.size(), 8192);
        const bool        binary   = std::find(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(checkLen), '\0') != buf.begin() + static_cast<std::ptrdiff_t>(checkLen);
        if (binary)
            return {{}, truncated, true};

        const std::size_t validLen = validUtf8PrefixLength(buf);
        buf.resize(validLen);
        return {std::move(buf), truncated, false};
    }

    SQuickLook CQuickLookProvider::quickLook(const std::filesystem::path& path) {
        SQuickLook q;
        q.name = path.filename().string();
        q.path = path.string();
        q.kind = "none";
        q.note = SMessage::key(EMessageKey::InfoNoPreview).toJsonString();

        struct stat st{};
        if (::stat(path.c_str(), &st) != 0) {
            q.note = SMessage::key(EMessageKey::InfoMissing).toJsonString();
            return q;
        }
        q.modified = static_cast<std::int64_t>(st.st_mtim.tv_sec);
        if (S_ISDIR(st.st_mode))
            return buildFolderQuickLook(path, std::move(q));
        if (!S_ISREG(st.st_mode))
            return q;

        q.sizeStr             = formatSize(static_cast<std::uint64_t>(st.st_size));
        q.mime                = QMimeDatabase{}.mimeTypeForFile(QString::fromStdString(q.path)).name().toStdString();
        const std::string ext = CFileClassifier::extension(q.name);

        if (ext == "gif" || q.mime == "image/gif") {
            q.kind     = "gif";
            q.mediaUrl = "file://" + encodeFilePath(path);
            q.imageUrl = q.mediaUrl;
            q.note.clear();
            return q;
        }

        if (CFileClassifier::isImageExt(ext) || q.mime.starts_with("image/")) {
            q.kind = "image";
            if (const auto preview = CLayeredImageExtractor::extractToCacheFile(path, q.modified); preview.has_value())
                q.imageUrl = "file://" + encodeFilePath(std::filesystem::path(*preview));
            else
                q.imageUrl = "file://" + encodeFilePath(path);
            q.thumbId = std::format("{}-{}", hexEncode(q.path), q.modified);
            q.note.clear();
            return q;
        }

        if (CArchiveService::kindOf(path).has_value())
            return buildArchiveQuickLook(path, std::move(q));

        if (ext == "pdf" || ext == "epub") {
            q.kind      = "document";
            q.thumbId   = std::format("{}-{}", hexEncode(q.path), q.modified);
            q.pageCount = static_cast<std::uint32_t>(std::max(0, CMupdfDocument::countPages(QString::fromStdString(q.path))));
            q.note.clear();
            return q;
        }

        if (CFileClassifier::isVideoExt(ext) || q.mime.starts_with("video/")) {
            q.kind     = "video";
            q.mediaUrl = "file://" + encodeFilePath(path);
            q.thumbId  = std::format("{}-{}", hexEncode(q.path), q.modified);
            q.note.clear();
            return q;
        }

        if (CFileClassifier::isAudioExt(ext) || q.mime.starts_with("audio/")) {
            q.kind          = "audio";
            q.mediaUrl      = "file://" + encodeFilePath(path);
            q.thumbId       = std::format("{}-{}", hexEncode(q.path), q.modified);
            const auto meta = CAudioMetadataReader::read(path);
            q.title         = meta.title;
            q.artist        = meta.artist;
            q.album         = meta.album;
            q.note.clear();
            return q;
        }

        const auto classified = CFileClassifier::classify(q.name, false);
        if (classified.thumbable) {
            q.kind    = "thumbnail";
            q.thumbId = std::format("{}-{}", hexEncode(q.path), q.modified);
            q.note    = SMessage::key(EMessageKey::InfoPressEnter).toJsonString();
            return q;
        }

        const auto head = readHead(path);
        if (head.looksBinary) {
            q.note = SMessage::key(EMessageKey::InfoBinaryFile).toJsonString();
            return q;
        }
        q.kind      = "text";
        q.language  = std::string(previewLanguageName(q.name, ext));
        q.text      = head.text;
        q.truncated = head.truncated;
        q.note.clear();
        return q;
    }

    std::string CQuickLookProvider::resolveNoteLink(const std::filesystem::path& sourcePath, std::string_view target) {
        const std::size_t hash = target.find('#');
        if (hash != std::string_view::npos)
            target = target.substr(0, hash);
        if (target.empty())
            return {};

        const std::filesystem::path dir = sourcePath.parent_path();
        std::vector<std::string>    candidates;
        if (target.front() == '/') {
            candidates.emplace_back(target);
        } else {
            const std::string base = (dir / std::filesystem::path(target)).string();
            candidates.push_back(base);
            if (!hasAsciiExtension(target)) {
                candidates.push_back(base + ".md");
                candidates.push_back(base + ".markdown");
                candidates.push_back(base + ".txt");
            }
        }

        for (const std::string& candidate : candidates) {
            struct stat st{};
            if (::stat(candidate.c_str(), &st) == 0 && (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode)))
                return candidate;
        }

        if (target.front() != '/') {
            const std::string base = (dir / std::filesystem::path(target)).string();
            return hasAsciiExtension(target) ? base : (base + ".md");
        }
        return std::string(target);
    }

    std::string_view CQuickLookProvider::guessKind(std::string_view path) {
        const std::size_t slash = path.rfind('/');
        const std::size_t dot   = path.rfind('.');
        if (dot == std::string_view::npos || dot + 1 >= path.size() || (slash != std::string_view::npos && dot < slash))
            return "unknown";
        const std::string                                 ext        = toLowerCopy(path.substr(dot + 1));
        static constexpr std::array<std::string_view, 12> kAudioExts = {"mp3", "flac", "ogg", "oga", "wav", "m4a", "m4b", "aac", "opus", "wma", "aiff", "ape"};
        static constexpr std::array<std::string_view, 13> kVideoExts = {"mp4", "webm", "mkv", "mov", "avi", "flv", "wmv", "m4v", "mpg", "mpeg", "ogv", "3gp", "ts"};
        if (std::ranges::find(kAudioExts, ext) != kAudioExts.end())
            return "audio";
        if (std::ranges::find(kVideoExts, ext) != kVideoExts.end())
            return "video";
        if (ext == "gif")
            return "gif";
        if (ext == "pdf" || ext == "epub")
            return "document";
        return "unknown";
    }

} // namespace loaf
