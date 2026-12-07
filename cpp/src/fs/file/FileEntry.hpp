#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace loaf {

    struct SFileEntry {
        std::string   name;
        std::string   nameLower;
        std::string   path;
        bool          isDir      = false;
        bool          isSymlink  = false;
        bool          isHidden   = false;
        std::uint64_t size       = 0;
        std::int64_t  modified   = 0;
        const char*   icon       = "file";
        const char*   systemIcon = "text-x-generic";
        const char*   category   = "file";
        bool          thumbable  = false;
        std::string   detail;
        std::string   displayName;
        std::string   customIconSpec  = {};
        std::string   customIconImage = {};

        bool          operator==(const SFileEntry&) const = default;
    };

    using EntryPtr = std::shared_ptr<const SFileEntry>;

    struct SClassifyResult {
        const char* icon       = "file";
        const char* systemIcon = "text-x-generic";
        const char* category   = "file";
        bool        thumbable  = false;
    };

    struct SSortSpec {
        std::string groupBy        = "none";
        bool        groupAscending = true;
        std::string key            = "name";
        bool        ascending      = true;
        std::string folders        = "first";

        bool        operator==(const SSortSpec&) const = default;
    };

} // namespace loaf
