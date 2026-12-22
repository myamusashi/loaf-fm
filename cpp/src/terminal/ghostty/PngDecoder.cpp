#include "PngDecoder.hpp"

#include "../../utils/PngUtil.hpp"

#include <ghostty/vt.h>

#include <csetjmp>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <vector>

namespace loaf::terminal {

    namespace {

        constexpr uint32_t kMaxDecodedDimension = 8192u;
        constexpr size_t   kMaxDecodedBytes     = 64u * 1024u * 1024u;

        struct SPngMemReader {
            const uint8_t* data   = nullptr;
            size_t         len    = 0;
            size_t         offset = 0;
        };

        void readPngMemory(png_structp pngPtr, png_bytep outBytes, png_size_t byteCount) {
            auto* reader = static_cast<SPngMemReader*>(png_get_io_ptr(pngPtr));
            if (!reader || byteCount > reader->len - reader->offset) {
                png_error(pngPtr, "Truncated PNG data");
                return;
            }
            std::memcpy(outBytes, reader->data + reader->offset, byteCount);
            reader->offset += byteCount;
        }

        struct SGhosttyAllocDeleter {
            const GhosttyAllocator* allocator = nullptr;
            size_t                  length    = 0;
            void                    operator()(uint8_t* ptr) const noexcept {
                if (ptr)
                    ghostty_free(allocator, ptr, length);
            }
        };

        bool decodePngCallback(void* /*userdata*/, const GhosttyAllocator* allocator, const uint8_t* data, size_t dataLen, GhosttySysImage* out) {
            if (!data || dataLen < 8 || !out || png_sig_cmp(data, 0, 8) != 0)
                return false;

            CPngReadGuard guard;
            if (!guard.isValid())
                return false;

            std::unique_ptr<uint8_t, SGhosttyAllocDeleter> pixelBuf;
            std::vector<png_bytep>                         rowPointers;

            if (setjmp(png_jmpbuf(guard.png())) != 0)
                return false;

            SPngMemReader reader{.data = data, .len = dataLen, .offset = 0};
            png_set_read_fn(guard.png(), &reader, readPngMemory);
            png_read_info(guard.png(), guard.info());

            const png_uint_32 width     = png_get_image_width(guard.png(), guard.info());
            const png_uint_32 height    = png_get_image_height(guard.png(), guard.info());
            const int         colorType = png_get_color_type(guard.png(), guard.info());
            const int         bitDepth  = png_get_bit_depth(guard.png(), guard.info());

            if (width == 0 || height == 0 || width > kMaxDecodedDimension || height > kMaxDecodedDimension)
                return false;

            const size_t totalBytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
            if (totalBytes == 0 || totalBytes > kMaxDecodedBytes)
                return false;

            configureRgbaTransforms(guard.png(), guard.info(), colorType, bitDepth);
            if (png_get_rowbytes(guard.png(), guard.info()) != static_cast<size_t>(width) * 4u)
                return false;

            auto* rawPixels = static_cast<uint8_t*>(ghostty_alloc(allocator, totalBytes));
            if (!rawPixels)
                return false;
            pixelBuf = std::unique_ptr<uint8_t, SGhosttyAllocDeleter>(rawPixels, SGhosttyAllocDeleter{allocator, totalBytes});

            rowPointers.resize(height);
            const size_t stride = static_cast<size_t>(width) * 4u;
            for (png_uint_32 y = 0; y < height; ++y)
                rowPointers[y] = pixelBuf.get() + static_cast<size_t>(y) * stride;

            png_read_image(guard.png(), rowPointers.data());
            png_read_end(guard.png(), nullptr);

            out->width    = width;
            out->height   = height;
            out->data     = pixelBuf.release();
            out->data_len = totalBytes;
            return true;
        }

    } // namespace

    void registerGhosttyPngDecoder() {
        static std::once_flag once;
        std::call_once(once, []() { ghostty_sys_set(GHOSTTY_SYS_OPT_DECODE_PNG, reinterpret_cast<const void*>(decodePngCallback)); });
    }

} // namespace loaf::terminal
