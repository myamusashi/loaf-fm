#pragma once

#include <png.h>

#include <memory>

namespace loaf {

    struct SPngReadDeleter {
        png_infop info = nullptr;
        void      operator()(png_structp png) const noexcept;
    };

    class CPngReadGuard {
      public:
        CPngReadGuard();

        [[nodiscard]] bool isValid() const noexcept {
            return mPng != nullptr && mPng.get_deleter().info != nullptr;
        }

        [[nodiscard]] png_structp png() const noexcept {
            return mPng.get();
        }

        [[nodiscard]] png_infop info() const noexcept {
            return mPng.get_deleter().info;
        }

      private:
        std::unique_ptr<png_struct, SPngReadDeleter> mPng;
    };

    void configureRgbaTransforms(png_structp pngPtr, png_infop infoPtr, int colorType, int bitDepth);

} // namespace loaf
