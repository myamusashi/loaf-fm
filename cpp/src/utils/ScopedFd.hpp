#pragma once

namespace loaf {

    // Small RAII wrapper for POSIX file descriptors.
    class CScopedFd {
      public:
        CScopedFd() = default;
        explicit CScopedFd(int fd) noexcept : mFd(fd) {}
        ~CScopedFd();

        CScopedFd(const CScopedFd&)            = delete ("CScopedFd is move-only; file descriptors cannot be copied");
        CScopedFd& operator=(const CScopedFd&) = delete ("CScopedFd is move-only; file descriptors cannot be copied");

        CScopedFd(CScopedFd&& other) noexcept;
        CScopedFd&        operator=(CScopedFd&& other) noexcept;

        [[nodiscard]] int get() const noexcept {
            return mFd;
        }
        [[nodiscard]] bool isValid() const noexcept {
            return mFd >= 0;
        }
        [[nodiscard]] int release() noexcept;
        void              reset(int fd = -1) noexcept;

      private:
        int mFd = -1;
    };

} // namespace loaf
