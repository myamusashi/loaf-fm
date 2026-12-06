#include "qr_encoder.hpp"

#include <qrencode.h>

#include <memory>

namespace loaf {

    namespace {

        struct SQrCodeDeleter {
            void operator()(QRcode* qr) const noexcept {
                if (qr != nullptr)
                    QRcode_free(qr);
            }
        };

    } // namespace

    SQrMatrix CQrEncoder::encode(std::string_view text) {
        SQrMatrix result;
        if (text.empty())
            return result;
        const std::string                       owned(text);
        std::unique_ptr<QRcode, SQrCodeDeleter> qr(QRcode_encodeString(owned.c_str(), 0, QR_ECLEVEL_M, QR_MODE_8, 1));
        if (!qr)
            return result;
        result.size = qr->width;
        result.bits.reserve(static_cast<std::size_t>(qr->width) * static_cast<std::size_t>(qr->width));
        for (int i = 0; i < qr->width * qr->width; ++i)
            result.bits.push_back((qr->data[i] & 1U) != 0U ? '1' : '0');
        return result;
    }

} // namespace loaf
