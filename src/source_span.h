#pragma once

#include <cstddef>

namespace cflat {

struct SourceSpan {
    /// Zero-based byte offset in the source buffer.
    std::size_t begin = 0;
    std::size_t length = 0;

    /// Offset immediately after this span.
    [[nodiscard]] constexpr std::size_t end() const {
        return begin + length;
    }
};

} // namespace cflat
