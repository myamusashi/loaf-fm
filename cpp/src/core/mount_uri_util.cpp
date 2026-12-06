#include "mount_uri_util.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

namespace loaf {

    std::string encodeFilePath(const std::filesystem::path& path) {
        const std::string          raw = path.string();
        std::string                out;
        constexpr std::string_view kSafe = "-_.~/!*'()";
        for (const unsigned char b : raw) {
            if (std::isalnum(b) != 0 || kSafe.find(static_cast<char>(b)) != std::string_view::npos)
                out.push_back(static_cast<char>(b));
            else
                out += std::format("%{:02X}", static_cast<unsigned int>(b));
        }
        return out;
    }

    std::filesystem::path decodeFilePath(std::string_view encoded) {
        auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return 10 + (c - 'a');
            if (c >= 'A' && c <= 'F')
                return 10 + (c - 'A');
            return -1;
        };

        std::string out;
        out.reserve(encoded.size());
        std::size_t i = 0;
        while (i < encoded.size()) {
            if (encoded[i] == '%' && i + 2 < encoded.size()) {
                const int hi = hexVal(encoded[i + 1]);
                const int lo = hexVal(encoded[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    const int decoded = (hi << 4) | lo;
                    if (decoded == 0)
                        return {};
                    out.push_back(static_cast<char>(decoded));
                    i += 3;
                    continue;
                }
            }
            out.push_back(encoded[i]);
            ++i;
        }
        return std::filesystem::path(out);
    }

    std::string unescapeMountPath(std::string_view escaped) {
        std::string out;
        out.reserve(escaped.size());
        std::size_t i = 0;
        while (i < escaped.size()) {
            if (escaped[i] == '\\' && i + 3 < escaped.size()) {
                const char d0 = escaped[i + 1];
                const char d1 = escaped[i + 2];
                const char d2 = escaped[i + 3];
                if (d0 >= '0' && d0 <= '7' && d1 >= '0' && d1 <= '7' && d2 >= '0' && d2 <= '7') {
                    const unsigned int val = static_cast<unsigned int>((d0 - '0') * 64 + (d1 - '0') * 8 + (d2 - '0'));
                    if (val <= 255U) {
                        out.push_back(static_cast<char>(val));
                        i += 4;
                        continue;
                    }
                }
            }
            out.push_back(escaped[i]);
            ++i;
        }
        return out;
    }

    namespace {

        template <typename... Ts>
        consteval std::array<std::string_view, sizeof...(Ts)> makeSortedTable(Ts... items) {
            std::array<std::string_view, sizeof...(Ts)> arr{std::string_view(items)...};
            std::ranges::sort(arr);
            return arr;
        }

        constexpr auto kVirtualFilesystems = makeSortedTable("proc", "sysfs", "devtmpfs", "devpts", "tmpfs", "cgroup", "cgroup2", "securityfs", "pstore", "debugfs", "tracefs",
                                                             "configfs", "fusectl", "mqueue", "hugetlbfs", "bpf", "autofs", "binfmt_misc", "efivarfs", "ramfs", "rpc_pipefs",
                                                             "nsfs", "overlay", "squashfs", "fuse.portal", "fuse.gvfsd-fuse", "selinuxfs");

        constexpr auto kRemoteFilesystems = makeSortedTable("nfs", "nfs4", "cifs", "smb3", "smbfs", "sshfs", "9p", "afs", "ceph", "glusterfs");

    } // namespace

    bool isVirtualFilesystem(std::string_view fsType) {
        return std::ranges::binary_search(kVirtualFilesystems, fsType);
    }

    bool isRemoteFilesystem(std::string_view fsType) {
        if (std::ranges::binary_search(kRemoteFilesystems, fsType))
            return true;
        return fsType.starts_with("fuse.") && fsType != "fuse.ntfs-3g" && fsType != "fuse.ntfs" && fsType != "fuse.exfat";
    }

} // namespace loaf
