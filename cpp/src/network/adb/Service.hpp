#pragma once

#include "../../core/Error.hpp"
#include "../../fs/DirectoryScanner.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loaf {

    struct SAdbLocation {
        std::string                                                    serial;
        std::string                                                    path = "/";

        [[nodiscard]] static std::optional<SAdbLocation>               parse(std::string_view input);
        [[nodiscard]] std::string                                      url() const;
        [[nodiscard]] std::string                                      rootUrl() const;
        [[nodiscard]] bool                                             isRoot() const;
        [[nodiscard]] std::optional<SAdbLocation>                      parent() const;
        [[nodiscard]] std::optional<SAdbLocation>                      child(std::string_view name) const;
        [[nodiscard]] std::string                                      title() const;
        [[nodiscard]] std::vector<std::pair<std::string, std::string>> breadcrumbs() const;

        bool                                                           operator==(const SAdbLocation&) const = default;
    };

    struct SAdbDevice {
        std::string        serial;
        std::string        state;
        std::string        model;
        std::string        product;
        std::string        transportId;
        std::uint64_t      totalBytes = 0;
        std::uint64_t      freeBytes  = 0;

        [[nodiscard]] bool isReady() const {
            return state == "device";
        }
        [[nodiscard]] std::string displayName() const;
        [[nodiscard]] std::string defaultEntryUrl() const;

        bool                      operator==(const SAdbDevice&) const = default;
    };

    // Discovers Android USB ADB devices, lists remote directories, and pulls files for preview/open via `adb`.
    class CAdbService {
      public:
        [[nodiscard]] static bool                                                   isAvailable();
        [[nodiscard]] static bool                                                   isAdbUri(std::string_view input);
        [[nodiscard]] static bool                                                   isValidSerial(std::string_view serial);
        [[nodiscard]] static std::optional<std::string>                             shellQuote(std::string_view arg);
        [[nodiscard]] static std::vector<SAdbDevice>                                parseDevicesOutput(std::string_view output);
        [[nodiscard]] static std::optional<std::pair<std::uint64_t, std::uint64_t>> parseDfOutput(std::string_view output);
        [[nodiscard]] static std::vector<SFileEntry>                                parseLsOutput(const SAdbLocation& dir, std::string_view output);
        [[nodiscard]] static std::optional<double>                                  parseTransferProgress(std::string_view chunk);

        [[nodiscard]] static std::vector<SAdbDevice>                                listDevices();
        static void                                                                 startListDevices(std::move_only_function<void(std::vector<SAdbDevice>)> onFinished);
        static void startListLocation(SAdbLocation location, std::move_only_function<void(TResult<std::vector<SFileEntry>>)> onFinished);
        static void startPullToTemp(SAdbLocation location, std::move_only_function<void(TResult<std::filesystem::path>)> onFinished);
    };

} // namespace loaf
