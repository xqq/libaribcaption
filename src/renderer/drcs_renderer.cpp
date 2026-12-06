/*
 * Copyright (C) 2021 magicxqq <xqq@xqq.im>. All rights reserved.
 *
 * This file is part of libaribcaption.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include "renderer/alphablend.hpp"
#include "renderer/bitmap.hpp"
#include "renderer/canvas.hpp"
#include "renderer/drcs_renderer.hpp"

namespace aribcaption {

bool DRCSRenderer::DrawDRCS(const DRCS& drcs, CharStyle style, ColorRGBA color, ColorRGBA stroke_color,
                            int stroke_width, int target_width, int target_height,
                            Bitmap& target_bmp, int target_x, int target_y) {
    if (drcs.width <= 0 || drcs.height <= 0 || target_width <= 0 || target_height <= 0 ||
        drcs.depth < 2 || drcs.depth_bits < 1 || drcs.depth_bits > 8 ||
        drcs.depth > (1 << drcs.depth_bits)) {
        return false;
    }

    uint64_t pixel_count = static_cast<uint64_t>(drcs.width) * static_cast<uint64_t>(drcs.height);
    uint64_t depth_bits = static_cast<uint64_t>(drcs.depth_bits);
    if (pixel_count > (UINT64_MAX - 7) / depth_bits) {
        return false;
    }
    uint64_t required_bytes = (pixel_count * depth_bits + 7) / 8;
    if (static_cast<uint64_t>(drcs.pixels.size()) < required_bytes) {
        return false;
    }

    Canvas canvas(target_bmp);

    // Draw stroke (border) if needed
    if (style & CharStyle::kCharStyleStroke) {
        Bitmap stroke_bitmap = DRCSToColoredBitmap(drcs, target_width, target_height, stroke_color);

        canvas.DrawBitmap(stroke_bitmap, target_x - stroke_width, target_y);
        canvas.DrawBitmap(stroke_bitmap, target_x + stroke_width, target_y);
        canvas.DrawBitmap(stroke_bitmap, target_x, target_y - stroke_width);
        canvas.DrawBitmap(stroke_bitmap, target_x, target_y + stroke_width);
    }

    // Draw DRCS with text color
    Bitmap text_bitmap = DRCSToColoredBitmap(drcs, target_width, target_height, color);
    canvas.DrawBitmap(text_bitmap, target_x, target_y);

    return true;
}

Bitmap DRCSRenderer::DRCSToColoredBitmap(const DRCS& drcs, int target_width, int target_height, ColorRGBA color) {
    Bitmap bitmap(target_width, target_height, PixelFormat::kRGBA8888);

    const float x_fraction = static_cast<float>(drcs.width) / static_cast<float>(target_width);
    const float y_fraction = static_cast<float>(drcs.height) / static_cast<float>(target_height);
    const unsigned int depth_bits = static_cast<unsigned int>(drcs.depth_bits);
    const uint32_t value_mask = (1u << depth_bits) - 1u;
    const uint32_t max_value = static_cast<uint32_t>(drcs.depth - 1);

    for (int y = 0; y < target_height; y++) {
        ColorRGBA* dest = bitmap.GetPixelAt(0, y);
        int drcs_y = std::min(static_cast<int>(y_fraction * static_cast<float>(y)), drcs.height - 1);
        uint64_t row_offset = static_cast<uint64_t>(drcs_y) * static_cast<uint64_t>(drcs.width);

        for (int x = 0; x < target_width; x++) {
            int drcs_x = std::min(static_cast<int>(x_fraction * static_cast<float>(x)), drcs.width - 1);

            uint64_t bit_pos = (row_offset + static_cast<uint64_t>(drcs_x)) * depth_bits;
            size_t byte_index = static_cast<size_t>(bit_pos >> 3);
            unsigned int bit_offset = static_cast<unsigned int>(bit_pos & 7u);

            uint32_t value = 0;
            if (bit_offset + depth_bits <= 8u) {
                unsigned int shift = 8u - (bit_offset + depth_bits);
                value = (static_cast<uint32_t>(drcs.pixels[byte_index]) >> shift) & value_mask;
            } else {
                uint32_t two_bytes = (static_cast<uint32_t>(drcs.pixels[byte_index]) << 8) |
                                     static_cast<uint32_t>(drcs.pixels[byte_index + 1]);
                unsigned int shift = 16u - (bit_offset + depth_bits);
                value = (two_bytes >> shift) & value_mask;
            }

            uint8_t grey = alphablend::Clamp255(255u * value / max_value);

            if (grey) {
                uint8_t alpha = (alphablend::WeightOf(grey) * color.a) >> 8;
                dest[x] = ColorRGBA(color, alpha);
            } else {
                dest[x] = ColorRGBA(0);
            }
        }
    }

    return bitmap;
}

}  // namespace aribcaption
