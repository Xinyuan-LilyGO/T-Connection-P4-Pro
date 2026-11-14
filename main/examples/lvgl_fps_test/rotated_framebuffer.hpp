#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fps_test
{
// All rectangle end coordinates are exclusive, including dirty bounds.
struct Rect
{
    int x1{}, y1{}, x2{}, y2{};
    bool empty() const { return x1 >= x2 || y1 >= y2; }
    void include(const Rect &other)
    {
        if (empty()) { *this = other; return; }
        x1 = std::min(x1, other.x1);
        y1 = std::min(y1, other.y1);
        x2 = std::max(x2, other.x2);
        y2 = std::max(y2, other.y2);
    }
};

// Rotate a packed/strided logical tile into a native RGB888 backbuffer.
// Iterate native rows so PSRAM destination writes are contiguous at every angle.
inline bool rotateRgb888(std::uint8_t *destination, int width, int height,
                         int degrees, Rect logical, const std::uint8_t *source,
                         std::size_t stride, Rect &native)
{
    const bool swap = degrees == 90 || degrees == 270;
    if (!destination || !source || width <= 0 || height <= 0 || logical.empty() ||
        logical.x1 < 0 || logical.y1 < 0 ||
        logical.x2 > (swap ? height : width) ||
        logical.y2 > (swap ? width : height) ||
        stride < static_cast<std::size_t>(logical.x2 - logical.x1) * 3)
        return false;

    const std::ptrdiff_t pitch = static_cast<std::ptrdiff_t>(stride);
    const int tile_width = logical.x2 - logical.x1;
    const int tile_height = logical.y2 - logical.y1;
    std::ptrdiff_t start{}, step_x{}, step_y{};
    switch (degrees)
    {
    case 0:
        native = logical;
        step_x = 3; step_y = pitch;
        break;
    case 90:
        native = {width - logical.y2, logical.x1, width - logical.y1, logical.x2};
        start = (tile_height - 1) * pitch;
        step_x = -pitch; step_y = 3;
        break;
    case 180:
        native = {width - logical.x2, height - logical.y2,
                  width - logical.x1, height - logical.y1};
        start = (tile_height - 1) * pitch + (tile_width - 1) * 3;
        step_x = -3; step_y = -pitch;
        break;
    case 270:
        native = {logical.y1, height - logical.x2, logical.y2, height - logical.x1};
        start = (tile_width - 1) * 3;
        step_x = pitch; step_y = -3;
        break;
    default:
        return false;
    }
    for (int y = native.y1; y < native.y2; ++y)
    {
        auto *out = destination + (static_cast<std::size_t>(y) * width + native.x1) * 3;
        auto offset = start;
        for (int x = native.x1; x < native.x2; ++x)
        {
            std::memcpy(out, source + offset, 3);
            out += 3;
            offset += step_x;
        }
        start += step_y;
    }
    return true;
}

// Call only after DMA has retired destination. Preserve untouched pixels in
// both buffers so the next PARTIAL frame starts from the current image.
inline void synchronizeRgb888(std::uint8_t *destination, const std::uint8_t *source,
                              int width, Rect dirty)
{
    for (int y = dirty.y1; y < dirty.y2; ++y)
    {
        const auto offset = (static_cast<std::size_t>(y) * width + dirty.x1) * 3;
        std::memcpy(destination + offset, source + offset, (dirty.x2 - dirty.x1) * 3);
    }
}
} // namespace fps_test
