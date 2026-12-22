#pragma once

#include "../../core/Error.hpp"

#include <filesystem>
#include <string_view>
#include <vector>

namespace loaf::archive {

    [[nodiscard]] bool                                        isSafeRelativeMember(std::string_view member);
    [[nodiscard]] bool                                        isLexicallyInside(const std::filesystem::path& child, const std::filesystem::path& root);
    [[nodiscard]] TResult<void>                               auditExtractedTree(const std::filesystem::path& stagingRoot);
    [[nodiscard]] TResult<std::vector<std::filesystem::path>> finalizeExtractedStaging(const std::filesystem::path& archivePath, const std::filesystem::path& staging,
                                                                                       const std::filesystem::path& targetDir, bool toFolder, std::string_view baseName);

} // namespace loaf::archive
