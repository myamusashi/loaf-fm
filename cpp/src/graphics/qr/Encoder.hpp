#pragma once

#include <string>
#include <string_view>

namespace loaf {

    struct SQrMatrix {
        int         size = 0;
        std::string bits;
    };

    class CQrEncoder {
      public:
        [[nodiscard]] static SQrMatrix encode(std::string_view text);
    };

} // namespace loaf
