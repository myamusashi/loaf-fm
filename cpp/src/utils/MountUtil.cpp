#include "MountUtil.hpp"

#include "ConstexprUtil.hpp"
#include "ScopedFd.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>

namespace loaf {

    std::string readProcMounts() {
        CScopedFd fd(::open("/proc/self/mounts", O_RDONLY | O_CLOEXEC));
        if (!fd.isValid())
            return {};
        std::string            out;
        std::array<char, 4096> buf{};
        for (;;) {
            const ssize_t n = ::read(fd.get(), buf.data(), buf.size());
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                break;
            }
            if (n == 0)
                break;
            out.append(buf.data(), static_cast<std::size_t>(n));
        }
        return out;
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

        constexpr auto kVirtualFilesystems = makeSortedStringViews("proc", "sysfs", "devtmpfs", "devpts", "tmpfs", "cgroup", "cgroup2", "securityfs", "pstore", "debugfs",
                                                                   "tracefs", "configfs", "fusectl", "mqueue", "hugetlbfs", "bpf", "autofs", "binfmt_misc", "efivarfs", "ramfs",
                                                                   "rpc_pipefs", "nsfs", "overlay", "squashfs", "fuse.portal", "fuse.gvfsd-fuse", "selinuxfs");

        constexpr auto kRemoteFilesystems = makeSortedStringViews("nfs", "nfs4", "cifs", "smb3", "smbfs", "sshfs", "9p", "afs", "ceph", "glusterfs");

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
