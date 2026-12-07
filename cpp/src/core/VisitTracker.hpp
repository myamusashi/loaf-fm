#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    class CVisitTracker {
      public:
        static void                                   recordVisit(std::string_view path);
        [[nodiscard]] static std::vector<std::string> frequent(std::size_t limit);
    };

} // namespace loaf
