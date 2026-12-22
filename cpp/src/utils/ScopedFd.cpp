#include "ScopedFd.hpp"

#include <unistd.h>

#include <utility>

namespace loaf {

    CScopedFd::~CScopedFd() {
        reset();
    }

    CScopedFd::CScopedFd(CScopedFd&& other) noexcept : mFd(std::exchange(other.mFd, -1)) {}

    CScopedFd& CScopedFd::operator=(CScopedFd&& other) noexcept {
        if (this != &other)
            reset(other.release());
        return *this;
    }

    int CScopedFd::release() noexcept {
        return std::exchange(mFd, -1);
    }

    void CScopedFd::reset(int fd) noexcept {
        if (mFd >= 0)
            ::close(mFd);
        mFd = fd;
    }

} // namespace loaf
