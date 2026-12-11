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

#include "preprocess.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace autoreframe {

LetterboxInfo letterbox_bgra_to_bgr_planar(const uint8_t *bgra, int src_w, int src_h, int src_stride, int dst_w,
					   int dst_h, float pad_value, float *out)
{
	LetterboxInfo info;
	const size_t plane = (size_t)dst_w * (size_t)dst_h;
	std::fill(out, out + plane * 3, pad_value);

	if (!bgra || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0)
		return info;

	const float scale = std::min((float)dst_w / (float)src_w, (float)dst_h / (float)src_h);
	const int rw = std::clamp((int)std::lround((float)src_w * scale), 1, dst_w);
	const int rh = std::clamp((int)std::lround((float)src_h * scale), 1, dst_h);
	info.scale = scale;
	info.resized_w = rw;
	info.resized_h = rh;

	const float inv_x = (float)src_w / (float)rw;
	const float inv_y = (float)src_h / (float)rh;

	/* Precompute horizontal sample positions. */
	std::vector<int> x0s((size_t)rw), x1s((size_t)rw);
	std::vector<float> fxs((size_t)rw);
	for (int x = 0; x < rw; x++) {
		float sx = ((float)x + 0.5f) * inv_x - 0.5f;
		sx = std::clamp(sx, 0.0f, (float)(src_w - 1));
		const int x0 = (int)sx;
		x0s[(size_t)x] = x0;
		x1s[(size_t)x] = std::min(x0 + 1, src_w - 1);
		fxs[(size_t)x] = sx - (float)x0;
	}

	float *out_b = out;
	float *out_g = out + plane;
	float *out_r = out + plane * 2;

	for (int y = 0; y < rh; y++) {
		float sy = ((float)y + 0.5f) * inv_y - 0.5f;
		sy = std::clamp(sy, 0.0f, (float)(src_h - 1));
		const int y0 = (int)sy;
		const int y1 = std::min(y0 + 1, src_h - 1);
		const float fy = sy - (float)y0;
		const uint8_t *row0 = bgra + (size_t)y0 * (size_t)src_stride;
		const uint8_t *row1 = bgra + (size_t)y1 * (size_t)src_stride;
		const size_t dst_row = (size_t)y * (size_t)dst_w;

		for (int x = 0; x < rw; x++) {
			const size_t i0 = (size_t)x0s[(size_t)x] * 4;
			const size_t i1 = (size_t)x1s[(size_t)x] * 4;
			const float fx = fxs[(size_t)x];
			const float w00 = (1.0f - fx) * (1.0f - fy);
			const float w01 = fx * (1.0f - fy);
			const float w10 = (1.0f - fx) * fy;
			const float w11 = fx * fy;
			const size_t d = dst_row + (size_t)x;
			for (int c = 0; c < 3; c++) {
				const float v = w00 * (float)row0[i0 + (size_t)c] + w01 * (float)row0[i1 + (size_t)c] +
						w10 * (float)row1[i0 + (size_t)c] + w11 * (float)row1[i1 + (size_t)c];
				float *dst = c == 0 ? out_b : (c == 1 ? out_g : out_r);
				dst[d] = v;
			}
		}
	}
	return info;
}

} // namespace autoreframe
