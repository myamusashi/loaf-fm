#include "SafeExtractor.hpp"

#include "../file/OperationRunner.hpp"

#include <cstdint>
#include <sys/stat.h>

namespace loaf::archive {

    namespace {

        constexpr std::size_t   kMaxExtractedEntries    = 200000U;
        constexpr std::uint64_t kMaxExtractedTotalBytes = 16ULL * 1024ULL * 1024ULL * 1024ULL;

    } // namespace

    bool isSafeRelativeMember(std::string_view member) {
        if (member.empty() || member.front() == '/' || member.find('\0') != std::string_view::npos)
            return false;
        const std::filesystem::path p(member);
        if (p.is_absolute())
            return false;
        for (const auto& comp : p) {
            if (comp == "..")
                return false;
        }
        return true;
    }

    bool isLexicallyInside(const std::filesystem::path& child, const std::filesystem::path& root) {
        const auto normChild = child.lexically_normal();
        const auto normRoot  = root.lexically_normal();
        auto       ic        = normChild.begin();
        auto       ir        = normRoot.begin();
        for (; ir != normRoot.end(); ++ir, ++ic) {
            if (ic == normChild.end() || *ic != *ir)
                return false;
        }
        return true;
    }

    TResult<void> auditExtractedTree(const std::filesystem::path& stagingRoot) {
        std::error_code                    ec;
        const auto                         canonRoot  = std::filesystem::canonical(stagingRoot, ec);
        const auto                         checkRoot  = ec ? stagingRoot.lexically_normal() : canonRoot;
        std::size_t                        entryCount = 0;
        std::uint64_t                      totalBytes = 0;
        std::vector<std::filesystem::path> stack{stagingRoot};

        while (!stack.empty()) {
            const auto cur = std::move(stack.back());
            stack.pop_back();
            ec.clear();
            auto it = std::filesystem::directory_iterator(cur, ec);
            while (!ec && it != std::filesystem::directory_iterator{}) {
                if (++entryCount > kMaxExtractedEntries)
                    return std::unexpected(SError{EErrorCode::InvalidArgument, "archive exceeds maximum entry count"});
                const auto  p = it->path();
                struct stat st{};
                if (::lstat(p.c_str(), &st) == 0) {
                    if (S_ISLNK(st.st_mode)) {
                        std::error_code linkEc;
                        const auto      target = std::filesystem::read_symlink(p, linkEc);
                        if (linkEc)
                            return std::unexpected(SError{EErrorCode::InvalidArgument, "unreadable archive symlink"});
                        if (target.is_absolute())
                            return std::unexpected(SError{EErrorCode::InvalidArgument, "archive contains absolute symlink"});
                        const auto resolved = (p.parent_path() / target).lexically_normal();
                        if (!isLexicallyInside(resolved, stagingRoot) && !isLexicallyInside(resolved, checkRoot))
                            return std::unexpected(SError{EErrorCode::InvalidArgument, "archive symlink escapes extraction directory"});
                    } else if (S_ISREG(st.st_mode)) {
                        if (st.st_size > 0) {
                            totalBytes += static_cast<std::uint64_t>(st.st_size);
                            if (totalBytes > kMaxExtractedTotalBytes)
                                return std::unexpected(SError{EErrorCode::InvalidArgument, "archive exceeds maximum uncompressed size"});
                        }
                    } else if (S_ISDIR(st.st_mode)) {
                        stack.push_back(p);
                    }
                }
                it.increment(ec);
            }
        }
        return {};
    }

    TResult<std::vector<std::filesystem::path>> finalizeExtractedStaging(const std::filesystem::path& /*archivePath*/, const std::filesystem::path& staging,
                                                                         const std::filesystem::path& targetDir, bool toFolder, std::string_view baseName) {
        auto cleanup = [&]() { (void)CFileOperationRunner::removeTree(staging); };
        if (auto audit = auditExtractedTree(staging); !audit.has_value()) {
            cleanup();
            return std::unexpected(audit.error());
        }

        std::vector<std::filesystem::path> topEntries;
        std::error_code                    ec;
        auto                               it = std::filesystem::directory_iterator(staging, ec);
        while (!ec && it != std::filesystem::directory_iterator{}) {
            topEntries.push_back(it->path());
            it.increment(ec);
        }

        std::vector<std::filesystem::path> placed;
        if (toFolder) {
            if (topEntries.size() == 1 && std::filesystem::is_directory(topEntries[0], ec)) {
                auto p = CFileOperationRunner::placeUnique(topEntries[0], targetDir, topEntries[0].filename().string());
                cleanup();
                if (!p.has_value())
                    return std::unexpected(p.error());
                placed.push_back(std::move(*p));
                return placed;
            }
            auto p = CFileOperationRunner::placeUnique(staging, targetDir, std::string(baseName));
            if (!p.has_value()) {
                cleanup();
                return std::unexpected(p.error());
            }
            placed.push_back(std::move(*p));
            return placed;
        }

        for (const auto& entry : topEntries) {
            auto p = CFileOperationRunner::placeUnique(entry, targetDir, entry.filename().string());
            if (!p.has_value()) {
                cleanup();
                return std::unexpected(p.error());
            }
            placed.push_back(std::move(*p));
        }
        cleanup();
        return placed;
    }

} // namespace loaf::archive
