#include "PngUtil.hpp"

namespace loaf {

    void SPngReadDeleter::operator()(png_structp png) const noexcept {
        if (png == nullptr)
            return;
        png_infop infoCopy = info;
        png_destroy_read_struct(&png, infoCopy != nullptr ? &infoCopy : nullptr, nullptr);
    }

    CPngReadGuard::CPngReadGuard() {
        png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
        if (png == nullptr)
            return;
        png_infop info = png_create_info_struct(png);
        mPng           = std::unique_ptr<png_struct, SPngReadDeleter>(png, SPngReadDeleter{info});
    }

    void configureRgbaTransforms(png_structp pngPtr, png_infop infoPtr, int colorType, int bitDepth) {
        if (bitDepth == 16)
            png_set_strip_16(pngPtr);
        if (colorType == PNG_COLOR_TYPE_PALETTE)
            png_set_palette_to_rgb(pngPtr);
        if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8)
            png_set_expand_gray_1_2_4_to_8(pngPtr);
        if (png_get_valid(pngPtr, infoPtr, PNG_INFO_tRNS) != 0)
            png_set_tRNS_to_alpha(pngPtr);
        if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA)
            png_set_gray_to_rgb(pngPtr);
        if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_PALETTE)
            png_set_filler(pngPtr, 0xFF, PNG_FILLER_AFTER);
        png_read_update_info(pngPtr, infoPtr);
    }

} // namespace loaf
