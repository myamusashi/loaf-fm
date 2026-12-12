#include "DiskUsageScanner.hpp"

#include "../../core/MountUriUtil.hpp"
#include "../../core/Util.hpp"
#include "../../desktop/DriveManager.hpp"
#include "../../desktop/FileInfoProvider.hpp"
#include "../../network/NetworkService.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <sys/stat.h>
#include <system_error>
#include <utility>
#include <vector>

namespace loaf {

    namespace {

        struct SDirDeleter {
            void operator()(DIR* handle) const noexcept {
                if (handle != nullptr)
                    (void)::closedir(handle);
            }
        };

        using TDirPtr = std::unique_ptr<DIR, SDirDeleter>;

        struct SDevIno {
            dev_t dev = 0;
            ino_t ino = 0;

            bool  operator==(const SDevIno&) const = default;
        };

        struct SDevInoHash {
            std::size_t operator()(const SDevIno& key) const noexcept {
                const auto h1 = std::hash<std::uint64_t>{}(static_cast<std::uint64_t>(key.dev));
                const auto h2 = std::hash<std::uint64_t>{}(static_cast<std::uint64_t>(key.ino));
                return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6U) + (h1 >> 2U));
            }
        };

        struct SStackFrame {
            std::size_t           nodeId = 0;
            std::filesystem::path dirPath;
            TDirPtr               preopened;
        };

        [[nodiscard]] std::uint64_t saturatingAdd(std::uint64_t a, std::uint64_t b) noexcept {
            constexpr auto kMax = std::numeric_limits<std::uint64_t>::max();
            return (b > kMax - a) ? kMax : (a + b);
        }

        [[nodiscard]] std::uint64_t saturatingMul512(std::uint64_t blocks) noexcept {
            constexpr auto kLimit = std::numeric_limits<std::uint64_t>::max() / 512ULL;
            return (blocks > kLimit) ? std::numeric_limits<std::uint64_t>::max() : (blocks * 512ULL);
        }

        [[nodiscard]] bool isStrictSubpath(std::string_view point, std::string_view root) {
            if (point.empty() || root.empty() || point == root)
                return false;
            if (root == "/")
                return point.starts_with('/') && point.size() > 1;
            return point.size() > root.size() && point.starts_with(root) && point[root.size()] == '/';
        }

        [[nodiscard]] std::string readMountsFile() {
            std::ifstream in("/proc/self/mounts");
            if (!in.is_open())
                return {};
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }

        bool aggregateBottomUp(std::vector<SDiskNode>& nodes, std::function_ref<bool()> cancelled) {
            // Children are always pushed after their parent (parentId < childId),
            // so a single reverse pass aggregates bottom-up without recursion.
            for (std::size_t id = nodes.size(); id-- > 1;) {
                if (cancelled() || workerStopRequested())
                    return false;
                const auto parentOpt = nodes[id].parent;
                if (!parentOpt.has_value())
                    continue;
                SDiskNode&  parent    = nodes[*parentOpt];
                const auto& child     = nodes[id];
                parent.allocatedBytes = saturatingAdd(parent.allocatedBytes, child.allocatedBytes);
                parent.logicalBytes   = saturatingAdd(parent.logicalBytes, child.logicalBytes);
                parent.fileCount      = saturatingAdd(parent.fileCount, child.fileCount);
                parent.dirCount       = saturatingAdd(parent.dirCount, child.dirCount);
                if (child.hasError)
                    parent.hasError = true;
            }
            return true;
        }

        bool sortChildren(std::vector<SDiskNode>& nodes, std::function_ref<bool()> cancelled) {
            for (std::size_t idx = 0; idx < nodes.size(); ++idx) {
                if (cancelled() || workerStopRequested())
                    return false;
                auto& children = nodes[idx].children;
                std::ranges::sort(children, [&](std::size_t a, std::size_t b) {
                    const SDiskNode& na = nodes[a];
                    const SDiskNode& nb = nodes[b];
                    if (na.allocatedBytes != nb.allocatedBytes)
                        return na.allocatedBytes > nb.allocatedBytes;
                    if (na.logicalBytes != nb.logicalBytes)
                        return na.logicalBytes > nb.logicalBytes;
                    if (na.isDir != nb.isDir)
                        return na.isDir && !nb.isDir;
                    return toLowerCopy(na.name) < toLowerCopy(nb.name);
                });
            }
            return true;
        }

    } // namespace

    bool CDiskUsageScanner::isSupportedTarget(const std::filesystem::path& path) {
        return !path.empty() && path.is_absolute() && !CNetworkService::isRemotePath(path);
    }

    TResult<std::filesystem::path> CDiskUsageScanner::validateTarget(const std::filesystem::path& path) {
        if (path.empty() || !path.is_absolute())
            return std::unexpected(SError{EErrorCode::InvalidArgument, "Only local folders can be analyzed"});
        if (CNetworkService::isRemotePath(path))
            return std::unexpected(SError{EErrorCode::InvalidArgument, "Remote folders are not supported yet"});

        struct stat lst{};
        if (::lstat(path.c_str(), &lst) != 0)
            return std::unexpected(SError{EErrorCode::IoError, "Folder is unavailable"});
        if (S_ISLNK(lst.st_mode) || !S_ISDIR(lst.st_mode))
            return std::unexpected(SError{EErrorCode::InvalidArgument, "Only real local folders can be analyzed"});

        std::error_code ec;
        const auto      canon = std::filesystem::canonical(path, ec);
        if (ec)
            return std::unexpected(SError{EErrorCode::IoError, "Folder is unavailable"});
        if (CNetworkService::isRemotePath(canon))
            return std::unexpected(SError{EErrorCode::InvalidArgument, "Remote or FUSE folders are not supported yet"});

        if (const auto mount = CFileInfoProvider::mountOf(canon); mount.has_value()) {
            const std::string& fsType = std::get<1>(*mount);
            if (isVirtualFilesystem(fsType) && fsType != "tmpfs" && fsType != "overlay")
                return std::unexpected(SError{EErrorCode::InvalidArgument, "Virtual filesystems are not supported"});
        }
        return canon;
    }

    std::unordered_set<std::string> CDiskUsageScanner::nestedMountPoints(const std::filesystem::path& root, std::string_view mountsContent) {
        std::unordered_set<std::string> nested;
        std::string                     rootStr = root.string();
        while (rootStr.size() > 1 && rootStr.back() == '/')
            rootStr.pop_back();

        std::istringstream in{std::string(mountsContent)};
        std::string        line;
        while (std::getline(in, line)) {
            std::istringstream ss(line);
            std::string        dev;
            std::string        rawPoint;
            if (!(ss >> dev >> rawPoint))
                continue;
            const std::string point = unescapeMountPath(rawPoint);
            if (isStrictSubpath(point, rootStr))
                nested.insert(point);
        }
        return nested;
    }

    std::optional<SDiskScanTree> CDiskUsageScanner::scanTree(const std::filesystem::path& root, std::function_ref<bool()> cancelled, TProgressCallback progress) {
        if (cancelled() || workerStopRequested())
            return std::nullopt;

        const auto valid = validateTarget(root);
        if (!valid.has_value())
            return SDiskScanTree::failed(root, valid.error().message);
        const std::filesystem::path& canon = valid.value();

        struct stat                  rootMeta{};
        if (::lstat(canon.c_str(), &rootMeta) != 0)
            return SDiskScanTree::failed(canon, std::generic_category().message(errno));
        const dev_t rootDev = rootMeta.st_dev;

        TDirPtr     rootDir(::opendir(canon.c_str()));
        if (!rootDir)
            return SDiskScanTree::failed(canon, std::generic_category().message(errno));

        const std::string                     rootStr      = canon.string();
        const auto                            mount        = CFileInfoProvider::mountOf(canon);
        const auto                            usage        = CDriveManager::statvfsMount(rootStr);
        const std::unordered_set<std::string> nestedMounts = nestedMountPoints(canon, readMountsFile());

        std::vector<SDiskNode>                nodes;
        nodes.push_back(SDiskNode{
            .id    = 0,
            .name  = SDiskScanTree::displayName(canon),
            .path  = rootStr,
            .isDir = true,
        });

        std::unordered_set<SDevIno, SDevInoHash> seenInodes;
        std::vector<SStackFrame>                 stack;
        stack.push_back(SStackFrame{0, canon, std::move(rootDir)});

        std::uint64_t errorCount   = 0;
        std::uint64_t scannedItems = 0;
        std::uint64_t totalAlloc   = 0;
        std::uint64_t totalLogical = 0;
        auto          lastEmit     = std::chrono::steady_clock::now();

        while (!stack.empty()) {
            if (cancelled() || workerStopRequested())
                return std::nullopt;

            SStackFrame frame = std::move(stack.back());
            stack.pop_back();

            TDirPtr dir = std::move(frame.preopened);
            if (!dir) {
                dir.reset(::opendir(frame.dirPath.c_str()));
                if (!dir) {
                    nodes[frame.nodeId].hasError = true;
                    ++errorCount;
                    continue;
                }
            }

            const int dirFd = ::dirfd(dir.get());
            for (;;) {
                if (cancelled() || workerStopRequested())
                    return std::nullopt;

                errno            = 0;
                const dirent* de = ::readdir(dir.get());
                if (de == nullptr) {
                    if (errno != 0) {
                        nodes[frame.nodeId].hasError = true;
                        ++errorCount;
                    }
                    break;
                }
                const char* rawName = de->d_name;
                if (std::strcmp(rawName, ".") == 0 || std::strcmp(rawName, "..") == 0)
                    continue;

                const std::filesystem::path entryPath    = frame.dirPath / rawName;
                const std::string           entryPathStr = entryPath.string();
                if (nestedMounts.contains(entryPathStr))
                    continue;

                struct stat st{};
                if (::fstatat(dirFd, rawName, &st, AT_SYMLINK_NOFOLLOW) != 0) {
                    nodes[frame.nodeId].hasError = true;
                    ++errorCount;
                    continue;
                }
                if (S_ISLNK(st.st_mode) || st.st_dev != rootDev)
                    continue;

                const bool    isDir   = S_ISDIR(st.st_mode);
                const bool    isFile  = S_ISREG(st.st_mode);
                std::uint64_t alloc   = 0;
                std::uint64_t logical = 0;
                if (isFile) {
                    const bool unique = (st.st_nlink <= 1) || seenInodes.insert(SDevIno{st.st_dev, st.st_ino}).second;
                    if (unique) {
                        alloc   = st.st_blocks > 0 ? saturatingMul512(static_cast<std::uint64_t>(st.st_blocks)) : 0ULL;
                        logical = st.st_size > 0 ? static_cast<std::uint64_t>(st.st_size) : 0ULL;
                    }
                }

                const std::size_t id = nodes.size();
                nodes.push_back(SDiskNode{
                    .id             = id,
                    .parent         = frame.nodeId,
                    .name           = rawName,
                    .path           = entryPathStr,
                    .isDir          = isDir,
                    .allocatedBytes = alloc,
                    .logicalBytes   = logical,
                    .fileCount      = isFile ? 1ULL : 0ULL,
                    .dirCount       = isDir ? 1ULL : 0ULL,
                });
                nodes[frame.nodeId].children.push_back(id);

                if (isDir)
                    stack.push_back(SStackFrame{id, entryPath, nullptr});

                ++scannedItems;
                totalAlloc   = saturatingAdd(totalAlloc, alloc);
                totalLogical = saturatingAdd(totalLogical, logical);
                if ((scannedItems % 256ULL) == 0ULL) {
                    yieldToInteractive();
                    const auto now = std::chrono::steady_clock::now();
                    if (now - lastEmit >= std::chrono::milliseconds(80)) {
                        progress(scannedItems, totalAlloc, totalLogical, entryPath);
                        lastEmit = now;
                    }
                }
            }
        }

        if (!aggregateBottomUp(nodes, cancelled) || !sortChildren(nodes, cancelled))
            return std::nullopt;

        SDiskScanTree tree;
        tree.rootPath     = rootStr;
        tree.mountPoint   = mount ? std::get<0>(*mount) : std::string{};
        tree.fsType       = mount ? std::get<1>(*mount) : std::string{};
        tree.fsTotalBytes = usage ? usage->first : 0ULL;
        tree.fsFreeBytes  = usage ? usage->second : 0ULL;
        tree.status       = errorCount > 0 ? "partial" : "complete";
        tree.errorCount   = errorCount;
        tree.errorMessage = errorCount > 0 ? std::format("{} unreadable item(s) skipped", errorCount) : std::string{};
        tree.nodes        = std::move(nodes);
        return tree;
    }

} // namespace loaf
