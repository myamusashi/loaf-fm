#pragma once

#include <filesystem>
#include <string>

namespace loaf {

    struct SAudioMetadata {
        std::string title;
        std::string artist;
        std::string album;
    };

    class CAudioMetadataReader {
      public:
        [[nodiscard]] static SAudioMetadata read(const std::filesystem::path& path);
    };

} // namespace loaf
