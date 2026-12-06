#include "quick_look_provider.hpp"

#include "../core/message.hpp"
#include "../core/mount_uri_util.hpp"
#include "../core/util.hpp"
#include "../fs/archive_service.hpp"
#include "../fs/file_classifier.hpp"

#include "qmimedatabase.h"
#include "qstring.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <format>
#include <vector>

namespace loaf {
    namespace {

        std::string hexEncodePath(std::string_view path) {
            static constexpr char kHex[] = "0123456789abcdef";
            std::string           out;
            out.reserve(path.size() * 2);
            for (const char raw : path) {
                const auto c = static_cast<unsigned char>(raw);
                out.push_back(kHex[(c >> 4U) & 0x0FU]);
                out.push_back(kHex[c & 0x0FU]);
            }
            return out;
        }

        // Trim trailing incomplete UTF-8 sequence if buffer was cut mid-character.
        std::size_t validUtf8PrefixLength(std::string_view bytes) {
            if (bytes.empty())
                return 0;
            std::size_t end = bytes.size();
            // Walk back at most 3 continuation bytes (10xxxxxx).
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

    } // namespace

    std::string_view CQuickLookProvider::previewLanguage(std::string_view ext) {
        if (ext == "md" || ext == "markdown")
            return "markdown";
        if (ext == "rs")
            return "rust";
        if (ext == "py" || ext == "pyw")
            return "python";
        if (ext == "js" || ext == "mjs" || ext == "cjs" || ext == "ts" || ext == "jsx" || ext == "tsx")
            return "javascript";
        if (ext == "c" || ext == "h")
            return "c";
        if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "hpp" || ext == "hh")
            return "cpp";
        if (ext == "java" || ext == "kt" || ext == "kts" || ext == "scala")
            return "java";
        if (ext == "go")
            return "go";
        if (ext == "sh" || ext == "bash" || ext == "zsh" || ext == "fish" || ext == "nu" || ext == "ps1" || ext == "bat" || ext == "cmd")
            return "shell";
        if (ext == "nix")
            return "nix";
        if (ext == "lua")
            return "lua";
        if (ext == "sql")
            return "sql";
        if (ext == "html" || ext == "htm" || ext == "xml" || ext == "svg" || ext == "qml" || ext == "xhtml")
            return "markup";
        if (ext == "css" || ext == "scss" || ext == "sass" || ext == "less")
            return "css";
        if (ext == "json" || ext == "json5" || ext == "jsonc")
            return "json";
        if (ext == "yaml" || ext == "yml" || ext == "toml" || ext == "ini" || ext == "conf" || ext == "cfg" || ext == "properties")
            return "yaml";
        if (ext == "rb" || ext == "php" || ext == "swift" || ext == "hs" || ext == "ml" || ext == "ex" || ext == "exs" || ext == "erl" || ext == "clj" || ext == "zig" ||
            ext == "dart" || ext == "r" || ext == "jl")
            return "c_like";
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
        if (S_ISDIR(st.st_mode)) {
            std::size_t     count = 0;
            std::error_code ec;
            auto            it = std::filesystem::directory_iterator(path, ec);
            while (!ec && it != std::filesystem::directory_iterator{}) {
                ++count;
                it.increment(ec);
            }
            q.kind = "folder";
            q.note = SMessage::key(EMessageKey::InfoFolderItems).count(count).toJsonString();
            return q;
        }
        if (!S_ISREG(st.st_mode))
            return q;

        q.sizeStr             = formatSize(static_cast<std::uint64_t>(st.st_size));
        q.mime                = QMimeDatabase{}.mimeTypeForFile(QString::fromStdString(q.path)).name().toStdString();
        const std::string ext = CFileClassifier::extension(q.name);

        if (CFileClassifier::isImageExt(ext) || q.mime.starts_with("image/")) {
            q.kind     = "image";
            q.imageUrl = "file://" + encodeFilePath(path);
            q.thumbId  = std::format("{}-{}", hexEncodePath(q.path), q.modified);
            q.note.clear();
            return q;
        }

        if (CArchiveService::kindOf(path).has_value()) {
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

        const auto classified = CFileClassifier::classify(q.name, false);
        if (CFileClassifier::isVideoExt(ext) || CFileClassifier::isAudioExt(ext) || classified.thumbable) {
            q.kind    = classified.thumbable ? "thumbnail" : "media";
            q.thumbId = std::format("{}-{}", hexEncodePath(q.path), q.modified);
            q.note    = SMessage::key(EMessageKey::InfoPressEnter).toJsonString();
            return q;
        }

        const auto head = readHead(path);
        if (head.looksBinary) {
            q.note = SMessage::key(EMessageKey::InfoBinaryFile).toJsonString();
            return q;
        }
        q.kind      = "text";
        q.language  = std::string(previewLanguage(ext));
        q.text      = head.text;
        q.truncated = head.truncated;
        q.note.clear();
        return q;
    }

} // namespace loaf
