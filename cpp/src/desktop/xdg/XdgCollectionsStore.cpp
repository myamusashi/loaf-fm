#include "XdgCollectionsStore.hpp"

#include "../../core/MountUriUtil.hpp"
#include "../../core/Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"

#include <algorithm>
#include <ctime>
#include <format>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_set>

namespace loaf {
    namespace {

        std::string replaceAll(std::string text, std::string_view from, std::string_view to) {
            if (from.empty())
                return text;
            std::size_t pos = 0;
            while ((pos = text.find(from, pos)) != std::string::npos) {
                text.replace(pos, from.size(), to);
                pos += to.size();
            }
            return text;
        }

        std::optional<std::string> readTextFile(const std::filesystem::path& path) {
            std::ifstream in(path);
            if (!in.is_open())
                return std::nullopt;
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }

        std::vector<std::string> splitLines(std::string_view text) {
            std::vector<std::string> lines;
            std::size_t              start = 0;
            while (start < text.size()) {
                std::size_t end = text.find('\n', start);
                if (end == std::string_view::npos)
                    end = text.size();
                std::string_view line = text.substr(start, end - start);
                if (!line.empty() && line.back() == '\r')
                    line.remove_suffix(1);
                lines.emplace_back(line);
                start = end < text.size() ? end + 1 : end;
            }
            return lines;
        }

        std::optional<std::string_view> xmlAttr(std::string_view tag, std::string_view name) {
            const std::string key = std::format(" {}=\"", name);
            const std::size_t pos = tag.find(key);
            if (pos == std::string_view::npos)
                return std::nullopt;
            const std::size_t start = pos + key.size();
            const std::size_t end   = tag.find('"', start);
            if (end == std::string_view::npos)
                return std::nullopt;
            return tag.substr(start, end - start);
        }

        std::string xmlUnescape(std::string_view input) {
            std::string s(input);
            s = replaceAll(std::move(s), "&lt;", "<");
            s = replaceAll(std::move(s), "&gt;", ">");
            s = replaceAll(std::move(s), "&quot;", "\"");
            s = replaceAll(std::move(s), "&apos;", "'");
            s = replaceAll(std::move(s), "&amp;", "&");
            return s;
        }

        std::string xmlEscape(std::string_view input) {
            std::string s(input);
            s = replaceAll(std::move(s), "&", "&amp;");
            s = replaceAll(std::move(s), "<", "&lt;");
            s = replaceAll(std::move(s), ">", "&gt;");
            s = replaceAll(std::move(s), "\"", "&quot;");
            return s;
        }

        std::string isoUtcNow() {
            const std::time_t now = std::time(nullptr);
            std::tm           tm{};
            gmtime_r(&now, &tm);
            return std::format("{:04d}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}Z", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
        }

        std::filesystem::path starredFile() {
            return configHome() / "loaf/starred.json";
        }

    } // namespace

    std::optional<std::filesystem::path> SBookmark::path() const {
        if (!uri.starts_with("file://"))
            return std::nullopt;
        return decodeFilePath(std::string_view(uri).substr(7));
    }

    std::string SBookmark::displayName() const {
        if (!label.empty())
            return label;
        if (const auto p = path()) {
            const std::string fname = p->filename().string();
            if (!fname.empty())
                return fname;
        }
        return uri;
    }

    std::filesystem::path CXdgCollectionsStore::bookmarksFile() {
        return configHome() / "gtk-3.0/bookmarks";
    }

    std::vector<SBookmark> CXdgCollectionsStore::parseBookmarks(std::string_view content) {
        std::vector<SBookmark> out;
        for (const std::string& rawLine : splitLines(content)) {
            const std::string line = trimCopy(rawLine);
            if (line.empty())
                continue;
            const std::size_t sp = line.find(' ');
            if (sp != std::string::npos)
                out.push_back(SBookmark{line.substr(0, sp), trimCopy(std::string_view(line).substr(sp + 1))});
            else
                out.push_back(SBookmark{line, {}});
        }
        return out;
    }

    std::string CXdgCollectionsStore::formatBookmarks(const std::vector<SBookmark>& list) {
        std::string out;
        for (const SBookmark& b : list) {
            out += b.uri;
            if (!b.label.empty()) {
                out.push_back(' ');
                out += b.label;
            }
            out.push_back('\n');
        }
        return out;
    }

    std::vector<SBookmark> CXdgCollectionsStore::bookmarks() {
        return parseBookmarks(readTextFile(bookmarksFile()).value_or(""));
    }

    std::string CXdgCollectionsStore::uriFor(const std::filesystem::path& path) {
        return "file://" + encodeFilePath(path);
    }

    TResult<void> CXdgCollectionsStore::addBookmark(const std::filesystem::path& path) {
        auto              list = bookmarks();
        const std::string uri  = uriFor(path);
        if (std::ranges::none_of(list, [&](const SBookmark& b) { return b.uri == uri; })) {
            list.push_back(SBookmark{uri, {}});
            return writeAtomic(bookmarksFile(), formatBookmarks(list));
        }
        return {};
    }

    TResult<void> CXdgCollectionsStore::removeBookmark(const std::filesystem::path& path) {
        auto              list   = bookmarks();
        const std::string uri    = uriFor(path);
        const std::size_t before = list.size();
        std::erase_if(list, [&](const SBookmark& b) { return b.uri == uri || b.path() == path; });
        if (list.size() != before)
            return writeAtomic(bookmarksFile(), formatBookmarks(list));
        return {};
    }

    TResult<void> CXdgCollectionsStore::renameBookmark(const std::filesystem::path& path, std::string_view label) {
        std::string sanitized(label);
        for (char& ch : sanitized) {
            if (ch == '\r' || ch == '\n')
                ch = ' ';
        }
        const std::string clean = trimCopy(sanitized);
        auto              list  = bookmarks();
        for (SBookmark& b : list) {
            if (b.path() == path)
                b.label = clean;
        }
        return writeAtomic(bookmarksFile(), formatBookmarks(list));
    }

    TResult<void> CXdgCollectionsStore::moveBookmark(const std::filesystem::path& path, std::size_t to) {
        auto       list = bookmarks();
        const auto it   = std::ranges::find_if(list, [&](const SBookmark& b) { return b.path() == path; });
        if (it == list.end())
            return {};
        SBookmark item = std::move(*it);
        list.erase(it);
        const std::size_t dest = std::min(to, list.size());
        list.insert(list.begin() + static_cast<std::ptrdiff_t>(dest), std::move(item));
        return writeAtomic(bookmarksFile(), formatBookmarks(list));
    }

    std::filesystem::path CXdgCollectionsStore::recentFile() {
        return dataHome() / "recently-used.xbel";
    }

    std::vector<std::pair<std::filesystem::path, std::string>> CXdgCollectionsStore::parseRecent(std::string_view content) {
        std::vector<std::pair<std::filesystem::path, std::string>> out;
        std::size_t                                                pos = 0;
        while ((pos = content.find("<bookmark ", pos)) != std::string_view::npos) {
            const std::size_t      end    = content.find('>', pos);
            const std::size_t      tagEnd = end == std::string_view::npos ? content.size() : end;
            const std::string_view tag    = content.substr(pos, tagEnd - pos);
            if (const auto rawHref = xmlAttr(tag, "href")) {
                const std::string href = xmlUnescape(*rawHref);
                if (href.starts_with("file://")) {
                    auto stamp = xmlAttr(tag, "modified");
                    if (!stamp)
                        stamp = xmlAttr(tag, "visited");
                    if (!stamp)
                        stamp = xmlAttr(tag, "added");
                    out.emplace_back(decodeFilePath(std::string_view(href).substr(7)), stamp ? std::string(*stamp) : std::string{});
                }
            }
            pos = tagEnd < content.size() ? tagEnd + 1 : content.size();
        }
        std::ranges::stable_sort(out, [](const auto& a, const auto& b) { return a.second > b.second; });
        return out;
    }

    std::vector<std::filesystem::path> CXdgCollectionsStore::recentFiles(std::size_t limit) {
        const std::string                  content = readTextFile(recentFile()).value_or("");
        std::unordered_set<std::string>    seen;
        std::vector<std::filesystem::path> out;
        std::error_code                    ec;
        for (auto& [p, stamp] : parseRecent(content)) {
            (void)stamp;
            if (out.size() >= limit)
                break;
            if (seen.insert(p.string()).second) {
                (void)std::filesystem::symlink_status(p, ec);
                if (!ec)
                    out.push_back(std::move(p));
            }
        }
        return out;
    }

    std::string CXdgCollectionsStore::addRecentIn(std::string_view content, const std::filesystem::path& path, std::string_view mime, std::string_view nowIso) {
        const std::string href   = xmlEscape(uriFor(path));
        const std::string needle = std::format("href=\"{}\"", href);
        if (const std::size_t pos = content.find(needle); pos != std::string_view::npos) {
            const std::size_t tagStart  = content.rfind("<bookmark", pos);
            const std::size_t start     = tagStart == std::string_view::npos ? pos : tagStart;
            const std::size_t tagEndRel = content.find('>', pos);
            const std::size_t end       = tagEndRel == std::string_view::npos ? content.size() : tagEndRel;
            std::string       tag(content.substr(start, end - start));
            for (const std::string_view key : {"modified", "visited"}) {
                const std::string k = std::format(" {}=\"", key);
                if (const std::size_t s = tag.find(k); s != std::string::npos) {
                    const std::size_t vs = s + k.size();
                    if (const std::size_t ve = tag.find('"', vs); ve != std::string::npos)
                        tag.replace(vs, ve - vs, nowIso);
                }
            }
            return std::string(content.substr(0, start)) + tag + std::string(content.substr(end));
        }

        const std::string safeMime = xmlEscape(mime.empty() ? "application/octet-stream" : mime);
        const std::string entry    = std::format("  <bookmark href=\"{0}\" added=\"{1}\" modified=\"{1}\" visited=\"{1}\">\n"
                                                    "    <info>\n"
                                                    "      <metadata owner=\"http://freedesktop.org\">\n"
                                                    "        <mime:mime-type type=\"{2}\"/>\n"
                                                    "        <bookmark:applications>\n"
                                                    "          <bookmark:application name=\"Loaf\" exec=\"&apos;loaf %u&apos;\" modified=\"{1}\" count=\"1\"/>\n"
                                                    "        </bookmark:applications>\n"
                                                    "      </metadata>\n"
                                                    "    </info>\n"
                                                    "  </bookmark>\n",
                                                 href, nowIso, safeMime);
        if (const std::size_t close = content.rfind("</xbel>"); close != std::string_view::npos)
            return std::string(content.substr(0, close)) + entry + std::string(content.substr(close));
        return std::format("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                           "<xbel version=\"1.0\"\n"
                           "      xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\"\n"
                           "      xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\"\n"
                           ">\n{}</xbel>\n",
                           entry);
    }

    void CXdgCollectionsStore::addRecent(const std::filesystem::path& path, std::string_view mime) {
        static std::mutex gRecentMutex;
        std::scoped_lock  lock(gRecentMutex);
        const auto        file    = recentFile();
        const std::string content = readTextFile(file).value_or("");
        if (!content.empty() && content.find("<xbel") == std::string::npos)
            return;
        const std::string updated = addRecentIn(content, path, mime, isoUtcNow());
        (void)writeAtomic(file, updated);
    }

    std::vector<std::filesystem::path> CXdgCollectionsStore::starred() {
        std::vector<std::filesystem::path> out;
        const auto                         raw = readTextFile(starredFile());
        if (!raw)
            return out;
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*raw));
        if (!doc.isArray())
            return out;
        for (const QJsonValue& v : doc.array()) {
            if (v.isString())
                out.emplace_back(v.toString().toStdString());
        }
        return out;
    }

    TResult<void> CXdgCollectionsStore::setStarred(const std::filesystem::path& path, bool on) {
        auto list = starred();
        std::erase(list, path);
        if (on)
            list.push_back(path);
        QJsonArray arr;
        for (const auto& p : list)
            arr.append(QString::fromStdString(p.string()));
        const QByteArray bytes = QJsonDocument(arr).toJson(QJsonDocument::Indented);
        return writeAtomic(starredFile(), bytes.toStdString());
    }

} // namespace loaf
