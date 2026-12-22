#include "FileUtil.hpp"

#include "ScopedFd.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <format>
#include <fstream>
#include <sstream>
#include <system_error>

namespace loaf {

    namespace {

        std::string envOrEmpty(const char* name) {
            const char* val = std::getenv(name);
            return val ? std::string(val) : std::string();
        }

    } // namespace

    std::optional<std::string> readTextFile(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::in | std::ios::binary);
        if (!file.is_open())
            return std::nullopt;
        std::ostringstream out;
        out << file.rdbuf();
        if (file.bad())
            return std::nullopt;
        return out.str();
    }

    TResult<void> writeAtomic(const std::filesystem::path& path, std::span<const std::byte> data) {
        std::error_code             ec;
        const std::filesystem::path parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
        if (path.has_parent_path()) {
            std::filesystem::create_directories(parent, ec);
            if (ec)
                return std::unexpected(SError{EErrorCode::IoError, ec.message()});
        }

        static std::atomic<std::uint64_t> seq{0};
        const std::string                 tmpName = std::format(".{}.loaf-tmp-{}-{}", path.filename().string(), ::getpid(), seq.fetch_add(1, std::memory_order_relaxed));
        const std::filesystem::path       tmpPath = parent / tmpName;

        CScopedFd                         fd(::open(tmpPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (!fd.isValid())
            return std::unexpected(SError{EErrorCode::IoError, std::format("failed to open temp file {}: {}", tmpPath.string(), std::generic_category().message(errno))});

        std::size_t written = 0;
        while (written < data.size()) {
            const ssize_t n = ::write(fd.get(), data.data() + written, data.size() - written);
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                const int err = errno;
                fd.reset();
                (void)::unlink(tmpPath.c_str());
                return std::unexpected(SError{EErrorCode::IoError, std::format("failed to write temp file {}: {}", tmpPath.string(), std::generic_category().message(err))});
            }
            written += static_cast<std::size_t>(n);
        }

        if (::fsync(fd.get()) != 0 && errno != EINVAL && errno != EROFS && errno != EOPNOTSUPP) {
            const int err = errno;
            fd.reset();
            (void)::unlink(tmpPath.c_str());
            return std::unexpected(SError{EErrorCode::IoError, std::format("failed to fsync temp file {}: {}", tmpPath.string(), std::generic_category().message(err))});
        }

        if (::close(fd.release()) != 0) {
            const int err = errno;
            (void)::unlink(tmpPath.c_str());
            return std::unexpected(SError{EErrorCode::IoError, std::format("failed to close temp file {}: {}", tmpPath.string(), std::generic_category().message(err))});
        }

        if (::rename(tmpPath.c_str(), path.c_str()) != 0) {
            const int err = errno;
            (void)::unlink(tmpPath.c_str());
            return std::unexpected(SError{EErrorCode::IoError, std::generic_category().message(err)});
        }

        CScopedFd dirFd(::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        if (dirFd.isValid())
            (void)::fsync(dirFd.get());
        return {};
    }

    TResult<void> writeAtomic(const std::filesystem::path& path, std::string_view data) {
        return writeAtomic(path, std::as_bytes(std::span{data.data(), data.size()}));
    }

    std::filesystem::path homeDir() {
        const std::string home = envOrEmpty("HOME");
        return home.empty() ? std::filesystem::path("/") : std::filesystem::path(home);
    }

    std::filesystem::path configHome() {
        const std::string xdg = envOrEmpty("XDG_CONFIG_HOME");
        return xdg.empty() ? (homeDir() / ".config") : std::filesystem::path(xdg);
    }

    std::filesystem::path dataHome() {
        const std::string xdg = envOrEmpty("XDG_DATA_HOME");
        return xdg.empty() ? (homeDir() / ".local/share") : std::filesystem::path(xdg);
    }

    std::filesystem::path cacheHome() {
        const std::string xdg = envOrEmpty("XDG_CACHE_HOME");
        return xdg.empty() ? (homeDir() / ".cache") : std::filesystem::path(xdg);
    }

    std::vector<std::filesystem::path> dataDirs() {
        std::string raw = envOrEmpty("XDG_DATA_DIRS");
        if (raw.find_first_not_of(" \t\r\n") == std::string::npos)
            raw = "/usr/local/share:/usr/share";

        std::vector<std::filesystem::path> dirs;
        std::size_t                        start = 0;
        while (start <= raw.size()) {
            const std::size_t colon = raw.find(':', start);
            const std::string part  = (colon == std::string::npos) ? raw.substr(start) : raw.substr(start, colon - start);
            if (!part.empty())
                dirs.emplace_back(part);
            if (colon == std::string::npos)
                break;
            start = colon + 1;
        }

        for (const char* extra : {"/run/current-system/sw/share", "/var/lib/flatpak/exports/share"}) {
            const std::filesystem::path extraPath(extra);
            if (std::find(dirs.begin(), dirs.end(), extraPath) == dirs.end())
                dirs.push_back(extraPath);
        }
        return dirs;
    }

    std::filesystem::path gvfsRootDir() {
        if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime != nullptr && runtime[0] != '\0')
            return std::filesystem::path(runtime) / "gvfs";
        return std::filesystem::path(std::format("/run/user/{}/gvfs", ::getuid()));
    }

} // namespace loaf
