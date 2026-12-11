/*
obs-autoreframe
Copyright (C) 2026 obs-autoreframe contributors

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include <cstdint>

namespace autoreframe {

struct LetterboxInfo {
	float scale = 1.0f; /* model pixels per source pixel */
	int resized_w = 0;
	int resized_h = 0;
};

/*
 * Resize a BGRA8 image (bilinear) into a planar BGR float tensor of
 * dst_w x dst_h, preserving aspect ratio. The image is placed at the
 * top-left corner and the remaining area is filled with pad_value.
 * Pixel values stay in the 0..255 range (YuNet and YOLOX expect that).
 * `out` must hold 3 * dst_w * dst_h floats.
 */
LetterboxInfo letterbox_bgra_to_bgr_planar(const uint8_t *bgra, int src_w, int src_h, int src_stride, int dst_w,
					   int dst_h, float pad_value, float *out);

} // namespace autoreframe
