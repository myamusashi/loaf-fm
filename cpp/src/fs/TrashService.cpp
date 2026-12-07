#include "TrashService.hpp"

#include "../core/Message.hpp"
#include "../core/MountUriUtil.hpp"
#include "../core/Util.hpp"
#include "file/FileOperationRunner.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace loaf {

    namespace {

        uid_t currentUid() {
            return ::getuid();
        }

        bool isStickyRealDir(const std::filesystem::path& p) {
            struct stat st{};
            if (::lstat(p.c_str(), &st) != 0)
                return false;
            return S_ISDIR(st.st_mode) && (st.st_mode & S_ISVTX) != 0;
        }

        bool ownedRealDir(const std::filesystem::path& p) {
            struct stat st{};
            if (::lstat(p.c_str(), &st) != 0)
                return false;
            return S_ISDIR(st.st_mode) && st.st_uid == currentUid();
        }

        bool usableTrash(const std::filesystem::path& root) {
            return ownedRealDir(root / "files") && ownedRealDir(root / "info");
        }

        TResult<void> ensureTrashDirs(const std::filesystem::path& root) {
            for (const char* sub : {"files", "info"}) {
                const auto  d = root / sub;
                struct stat st{};
                if (::lstat(d.c_str(), &st) != 0) {
                    std::error_code ec;
                    std::filesystem::create_directories(d, ec);
                    if (ec)
                        return std::unexpected(SError{EErrorCode::IoError, ec.message()});
                    (void)::chmod(d.c_str(), 0700);
                }
            }
            if (!usableTrash(root))
                return std::unexpected(SError{EErrorCode::PermissionDenied, SMessage::key(EMessageKey::TrashErrorUnsafe).toJsonString()});
            return {};
        }

        TResult<std::filesystem::path> absoluteNoFollow(const std::filesystem::path& p) {
            const auto name = p.filename();
            if (name.empty())
                return std::unexpected(SError{EErrorCode::InvalidArgument, SMessage::key(EMessageKey::TrashErrorNoFilename).toJsonString()});
            std::error_code       ec;
            std::filesystem::path parent = p.parent_path();
            if (parent.empty())
                parent = std::filesystem::current_path(ec);
            if (ec)
                return std::unexpected(SError{EErrorCode::IoError, ec.message()});
            const auto canonParent = std::filesystem::canonical(parent, ec);
            if (ec)
                return std::unexpected(SError{EErrorCode::IoError, ec.message()});
            return canonParent / name;
        }

        std::optional<std::filesystem::path> topdirOf(const std::filesystem::path& p) {
            struct stat st{};
            if (::lstat(p.c_str(), &st) != 0)
                return std::nullopt;
            const dev_t           dev = st.st_dev;
            std::filesystem::path cur = p;
            for (;;) {
                const auto parent = cur.parent_path();
                if (parent.empty() || parent == cur)
                    return cur;
                struct stat pst{};
                if (::stat(parent.c_str(), &pst) == 0 && pst.st_dev == dev)
                    cur = parent;
                else
                    return cur;
            }
        }

        std::optional<std::filesystem::path> topdirTrash(const std::filesystem::path& topdir, bool create) {
            const auto shared = topdir / ".Trash";
            if (isStickyRealDir(shared)) {
                const auto mine = shared / std::to_string(currentUid());
                if (ownedRealDir(mine) || (create && ::mkdir(mine.c_str(), 0700) == 0)) {
                    if (!create || ensureTrashDirs(mine).has_value())
                        return mine;
                }
            }

            const auto  personal = topdir / std::format(".Trash-{}", currentUid());
            struct stat st{};
            if (::lstat(personal.c_str(), &st) == 0) {
                if (S_ISDIR(st.st_mode) && st.st_uid == currentUid() && (st.st_mode & 0077) == 0) {
                    if (!create || ensureTrashDirs(personal).has_value())
                        return personal;
                }
                return std::nullopt;
            }
            if (!create)
                return std::nullopt;
            if (::mkdir(personal.c_str(), 0700) != 0)
                return std::nullopt;
            (void)::chmod(personal.c_str(), 0700);
            if (!ensureTrashDirs(personal).has_value())
                return std::nullopt;
            return personal;
        }

        TResult<std::pair<std::filesystem::path, std::optional<std::filesystem::path>>> trashFor(const std::filesystem::path& abs) {
            const auto      home = CTrashService::homeTrash();
            std::error_code ec;
            std::filesystem::create_directories(home, ec);

            struct stat itemSt{};
            if (::lstat(abs.c_str(), &itemSt) != 0)
                return std::unexpected(SError{EErrorCode::NotFound, std::generic_category().message(errno)});

            struct stat homeSt{};
            if (::stat(home.c_str(), &homeSt) == 0 && homeSt.st_dev == itemSt.st_dev) {
                if (auto r = ensureTrashDirs(home); !r.has_value())
                    return std::unexpected(r.error());
                return std::pair{home, std::optional<std::filesystem::path>{}};
            }

            const auto top = topdirOf(abs);
            if (!top.has_value())
                return std::unexpected(SError{EErrorCode::IoError, SMessage::key(EMessageKey::TrashErrorNoMountpoint).toJsonString()});

            if (const auto t = topdirTrash(*top, true); t.has_value())
                return std::pair{*t, top};
            return std::unexpected(SError{EErrorCode::PermissionDenied, SMessage::key(EMessageKey::TrashErrorNoUsable).toJsonString()});
        }

        TResult<std::string> reserveInfo(const std::filesystem::path& root, std::string_view name, std::string_view contents) {
            const auto                  infoDir  = root / "info";
            const auto                  filesDir = root / "files";
            const std::filesystem::path p(name);
            const std::string           stem = p.stem().empty() ? std::string(name) : p.stem().string();
            const std::string           ext  = p.extension().string();

            for (std::uint32_t i = 0;; ++i) {
                const std::string cand = (i == 0) ? std::string(name) : std::format("{}.{}{}", stem, i, ext);
                struct stat       st{};
                if (::lstat((filesDir / cand).c_str(), &st) == 0)
                    continue;
                const auto infoPath = infoDir / std::format("{}.trashinfo", cand);
                CScopedFd  fd(::open(infoPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
                if (!fd.isValid()) {
                    if (errno == EEXIST)
                        continue;
                    return std::unexpected(SError{EErrorCode::IoError, std::generic_category().message(errno)});
                }
                std::size_t written = 0;
                while (written < contents.size()) {
                    const ssize_t w = ::write(fd.get(), contents.data() + written, contents.size() - written);
                    if (w < 0) {
                        if (errno == EINTR)
                            continue;
                        const int err = errno;
                        fd.reset();
                        (void)::unlink(infoPath.c_str());
                        return std::unexpected(SError{EErrorCode::IoError, std::generic_category().message(err)});
                    }
                    written += static_cast<std::size_t>(w);
                }
                if (::close(fd.release()) != 0) {
                    const int err = errno;
                    (void)::unlink(infoPath.c_str());
                    return std::unexpected(SError{EErrorCode::IoError, std::generic_category().message(err)});
                }
                return cand;
            }
        }

        std::optional<std::filesystem::path> rootTopdir(const std::filesystem::path& root) {
            if (root == CTrashService::homeTrash())
                return std::nullopt;
            const std::string name = root.filename().string();
            if (name.starts_with(".Trash-"))
                return root.parent_path();
            return root.parent_path().parent_path();
        }

        bool pathStartsWith(const std::filesystem::path& p, const std::filesystem::path& prefix) {
            auto ip = p.begin();
            auto ix = prefix.begin();
            for (; ix != prefix.end(); ++ix, ++ip) {
                if (ip == p.end() || *ip != *ix)
                    return false;
            }
            return true;
        }

        std::optional<std::filesystem::path> stripPrefixLexical(const std::filesystem::path& p, const std::filesystem::path& prefix) {
            auto ip = p.begin();
            auto ix = prefix.begin();
            for (; ix != prefix.end(); ++ix, ++ip) {
                if (ip == p.end() || *ip != *ix)
                    return std::nullopt;
            }
            std::filesystem::path rel;
            for (; ip != p.end(); ++ip)
                rel /= *ip;
            return rel;
        }

        std::string_view nextSpaceToken(std::string_view& rest) {
            while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) != 0)
                rest.remove_prefix(1);
            std::size_t end = 0;
            while (end < rest.size() && std::isspace(static_cast<unsigned char>(rest[end])) == 0)
                ++end;
            const std::string_view tok = rest.substr(0, end);
            rest.remove_prefix(end);
            return tok;
        }

    } // namespace

    std::filesystem::path CTrashService::homeTrash() {
        return dataHome() / "Trash";
    }

    std::string CTrashService::localTimestamp() {
        const std::time_t now = std::time(nullptr);
        std::tm           tm{};
        ::localtime_r(&now, &tm);
        return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    }

    std::optional<std::pair<std::filesystem::path, std::string>> CTrashService::parseInfo(std::string_view content) {
        bool                                 inGroup = false;
        std::optional<std::filesystem::path> path;
        std::string                          date;

        std::size_t                          pos = 0;
        while (pos < content.size()) {
            const std::size_t nl   = content.find('\n', pos);
            std::string_view  line = (nl == std::string_view::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
            pos                    = (nl == std::string_view::npos) ? content.size() : nl + 1;
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())) != 0)
                line.remove_suffix(1);
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front())) != 0)
                line.remove_prefix(1);
            if (line.starts_with('[')) {
                inGroup = (line == "[Trash Info]");
                continue;
            }
            if (!inGroup)
                continue;
            if (line.starts_with("Path="))
                path = decodeFilePath(line.substr(5));
            else if (line.starts_with("DeletionDate="))
                date.assign(line.substr(13));
        }

        if (!path.has_value() || path->empty())
            return std::nullopt;
        return std::pair{*path, date};
    }

    std::vector<std::filesystem::path> CTrashService::allTrashDirs() {
        std::vector<std::filesystem::path> out = {homeTrash()};
        std::ifstream                      in("/proc/self/mounts");
        std::string                        line;
        while (std::getline(in, line)) {
            std::string_view       rest   = line;
            const std::string_view dev    = nextSpaceToken(rest);
            const std::string_view mnt    = nextSpaceToken(rest);
            const std::string_view fsType = nextSpaceToken(rest);
            if (dev.empty() || mnt.empty() || fsType.empty())
                continue;
            if (isVirtualFilesystem(fsType))
                continue;
            const std::filesystem::path mntPath(unescapeMountPath(mnt));
            if (const auto t = topdirTrash(mntPath, false); t.has_value()) {
                if (std::ranges::find(out, *t) == out.end())
                    out.push_back(*t);
            }
        }
        return out;
    }

    TResult<STrashedItem> CTrashService::trash(const std::filesystem::path& path) {
        const auto absRes = absoluteNoFollow(path);
        if (!absRes.has_value())
            return std::unexpected(absRes.error());
        const auto&       abs  = absRes.value();
        const std::string name = abs.filename().string();
        if (name.empty())
            return std::unexpected(SError{EErrorCode::InvalidArgument, SMessage::key(EMessageKey::TrashErrorNoFilename).toJsonString()});

        const auto destRes = trashFor(abs);
        if (!destRes.has_value())
            return std::unexpected(destRes.error());
        const auto& [root, topdir] = destRes.value();

        if (pathStartsWith(abs, root))
            return std::unexpected(SError{EErrorCode::InvalidArgument, SMessage::key(EMessageKey::TrashErrorAlready).toJsonString()});
        if (topdir.has_value() && abs == *topdir)
            return std::unexpected(SError{EErrorCode::InvalidArgument, SMessage::key(EMessageKey::TrashErrorNoUsable).toJsonString()});

        std::filesystem::path shownPath = abs;
        if (topdir.has_value()) {
            if (const auto rel = stripPrefixLexical(abs, *topdir); rel.has_value() && !rel->empty())
                shownPath = *rel;
        }

        const std::string deleted  = localTimestamp();
        const std::string contents = std::format("[Trash Info]\nPath={}\nDeletionDate={}\n", encodeFilePath(shownPath), deleted);
        const auto        chosen   = reserveInfo(root, name, contents);
        if (!chosen.has_value())
            return std::unexpected(chosen.error());

        const auto infoPath    = root / "info" / std::format("{}.trashinfo", *chosen);
        const auto trashedPath = root / "files" / *chosen;
        if (const auto renRes = CFileOperationRunner::renameNoReplace(abs, trashedPath); !renRes.has_value()) {
            std::error_code ec;
            std::filesystem::remove(infoPath, ec);
            return std::unexpected(renRes.error());
        }

        return STrashedItem{abs, trashedPath, infoPath, deleted};
    }

    namespace {

        std::optional<STrashedItem> loadTrashedItem(const std::optional<std::filesystem::path>& top, const std::filesystem::path& infoPath, const std::filesystem::path& trashed) {
            struct stat st{};
            if (::lstat(trashed.c_str(), &st) != 0)
                return std::nullopt;
            std::ifstream in(infoPath, std::ios::binary | std::ios::ate);
            if (!in)
                return std::nullopt;
            const auto sz = in.tellg();
            if (sz <= 0)
                return std::nullopt;
            std::string content(static_cast<std::size_t>(sz), '\0');
            in.seekg(0, std::ios::beg);
            if (!in.read(content.data(), static_cast<std::streamsize>(content.size())))
                return std::nullopt;
            const auto parsed = CTrashService::parseInfo(content);
            if (!parsed.has_value())
                return std::nullopt;

            const auto& [p, deleted] = *parsed;
            for (const auto& comp : p) {
                if (comp == "..")
                    return std::nullopt;
            }

            std::filesystem::path original;
            if (!top.has_value()) {
                if (!p.is_absolute())
                    return std::nullopt;
                original = p;
            } else {
                if (!p.is_absolute())
                    original = *top / p;
                else if (pathStartsWith(p, *top))
                    original = p;
                else
                    return std::nullopt;
            }
            return STrashedItem{std::move(original), trashed, infoPath, deleted};
        }

    } // namespace

    std::vector<STrashedItem> CTrashService::list() {
        return listIn(allTrashDirs());
    }

    std::vector<STrashedItem> CTrashService::listIn(std::span<const std::filesystem::path> roots) {
        std::vector<STrashedItem> out;
        for (const auto& root : roots) {
            if (!usableTrash(root))
                continue;
            const auto      top = rootTopdir(root);
            std::error_code ec;
            auto            it = std::filesystem::directory_iterator(root / "info", ec);
            while (!ec && it != std::filesystem::directory_iterator{}) {
                const auto entryPath = it->path();
                it.increment(ec);
                const std::string      fname = entryPath.filename().string();
                const std::string_view sv(fname);
                if (!sv.ends_with(".trashinfo"))
                    continue;
                const std::string stem(sv.substr(0, sv.size() - 10));
                if (auto item = loadTrashedItem(top, entryPath, root / "files" / stem); item.has_value())
                    out.push_back(std::move(*item));
            }
        }
        return out;
    }

    bool CTrashService::isEmpty() {
        for (const auto& root : allTrashDirs()) {
            if (!usableTrash(root))
                continue;
            const auto      top = rootTopdir(root);
            std::error_code ec;
            auto            it = std::filesystem::directory_iterator(root / "info", ec);
            while (!ec && it != std::filesystem::directory_iterator{}) {
                const auto entryPath = it->path();
                it.increment(ec);
                const std::string      fname = entryPath.filename().string();
                const std::string_view sv(fname);
                if (!sv.ends_with(".trashinfo"))
                    continue;
                const std::string stem(sv.substr(0, sv.size() - 10));
                if (loadTrashedItem(top, entryPath, root / "files" / stem).has_value())
                    return false;
            }
        }
        return true;
    }

    std::optional<STrashedItem> CTrashService::lookup(const std::filesystem::path& trashed) {
        if (trashed.has_parent_path() && trashed.parent_path().filename() == "files") {
            const auto root     = trashed.parent_path().parent_path();
            const auto infoPath = root / "info" / (trashed.filename().string() + ".trashinfo");
            if (usableTrash(root)) {
                if (auto direct = loadTrashedItem(rootTopdir(root), infoPath, trashed); direct.has_value())
                    return direct;
            }
        }
        for (auto& item : list()) {
            if (item.trashed == trashed)
                return item;
        }
        return std::nullopt;
    }

    TResult<std::filesystem::path> CTrashService::restore(const STrashedItem& item) {
        const auto      parent = item.original.has_parent_path() ? item.original.parent_path() : std::filesystem::path("/");
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
        if (ec)
            return std::unexpected(SError{EErrorCode::IoError, ec.message()});

        const auto     target = CFileOperationRunner::uniqueName(parent, item.original.filename().string());
        CSilentMonitor silent;
        if (auto r = CFileOperationRunner::movePath(item.trashed, target, silent); !r.has_value())
            return std::unexpected(r.error());
        std::filesystem::remove(item.info, ec);
        return target;
    }

    TResult<void> CTrashService::erase(const STrashedItem& item) {
        if (auto r = CFileOperationRunner::removeTree(item.trashed); !r.has_value())
            return r;
        std::error_code ec;
        std::filesystem::remove(item.info, ec);
        return {};
    }

    TResult<void> CTrashService::emptyAll() {
        return emptyIn(allTrashDirs());
    }

    TResult<void> CTrashService::emptyIn(std::span<const std::filesystem::path> roots) {
        std::optional<SError> firstErr;
        for (const auto& root : roots) {
            if (!usableTrash(root))
                continue;
            const auto      filesDir = root / "files";
            const auto      infoDir  = root / "info";
            std::error_code ec;
            auto            fileIt = std::filesystem::directory_iterator(filesDir, ec);
            while (!ec && fileIt != std::filesystem::directory_iterator{}) {
                const auto entryPath = fileIt->path();
                const auto stem      = entryPath.filename().string();
                if (auto r = CFileOperationRunner::removeTree(entryPath); r.has_value()) {
                    std::error_code rmEc;
                    std::filesystem::remove(infoDir / std::format("{}.trashinfo", stem), rmEc);
                } else if (!firstErr.has_value()) {
                    firstErr = r.error();
                }
                fileIt.increment(ec);
            }
            ec.clear();
            auto infoIt = std::filesystem::directory_iterator(infoDir, ec);
            while (!ec && infoIt != std::filesystem::directory_iterator{}) {
                const auto             infoPath = infoIt->path();
                const std::string      fname    = infoPath.filename().string();
                const std::string_view sv(fname);
                bool                   removeInfo = true;
                if (sv.ends_with(".trashinfo")) {
                    const std::string stem(sv.substr(0, sv.size() - 10));
                    struct stat       st{};
                    if (::lstat((filesDir / stem).c_str(), &st) == 0)
                        removeInfo = false;
                }
                if (removeInfo) {
                    if (auto r = CFileOperationRunner::removeTree(infoPath); !r.has_value() && !firstErr.has_value())
                        firstErr = r.error();
                }
                infoIt.increment(ec);
            }
            std::error_code dsEc;
            std::filesystem::remove(root / "directorysizes", dsEc);
        }
        if (firstErr.has_value())
            return std::unexpected(*firstErr);
        return {};
    }

    bool CTrashService::isInTrash(const std::filesystem::path& path) {
        for (const auto& root : allTrashDirs()) {
            if (pathStartsWith(path, root / "files"))
                return true;
        }
        return false;
    }

} // namespace loaf
