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

#include "decoders.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace autoreframe {

static const int kStrides[3] = {8, 16, 32};

std::vector<Detection> decode_yunet(const YuNetOutputs &out, int input_w, int input_h, float scale,
				    float score_threshold)
{
	std::vector<Detection> dets;
	if (scale <= 0.0f)
		return dets;

	for (int s = 0; s < 3; s++) {
		if (!out.cls[s] || !out.obj[s] || !out.bbox[s])
			continue;
		const int stride = kStrides[s];
		const int cols = input_w / stride;
		const int rows = input_h / stride;
		for (int r = 0; r < rows; r++) {
			for (int c = 0; c < cols; c++) {
				const size_t i = (size_t)r * (size_t)cols + (size_t)c;
				const float cls = std::clamp(out.cls[s][i], 0.0f, 1.0f);
				const float obj = std::clamp(out.obj[s][i], 0.0f, 1.0f);
				const float score = std::sqrt(cls * obj);
				if (score < score_threshold)
					continue;
				const float *b = out.bbox[s] + i * 4;
				const float cx = ((float)c + b[0]) * (float)stride;
				const float cy = ((float)r + b[1]) * (float)stride;
				const float w = std::exp(b[2]) * (float)stride;
				const float h = std::exp(b[3]) * (float)stride;
				Detection d;
				d.box = Rect{(cx - w * 0.5f) / scale, (cy - h * 0.5f) / scale, w / scale, h / scale};
				d.score = score;
				d.cls = SubjectClass::Face;
				dets.push_back(d);
			}
		}
	}
	return dets;
}

std::vector<Detection> decode_yolox(const float *out, int num_anchors, int num_attrs, int input_w, int input_h,
				    float scale, float score_threshold, int class_id)
{
	std::vector<Detection> dets;
	if (!out || scale <= 0.0f || num_attrs < 5 + class_id + 1)
		return dets;

	int idx = 0;
	for (int s = 0; s < 3; s++) {
		const int stride = kStrides[s];
		const int cols = input_w / stride;
		const int rows = input_h / stride;
		for (int gy = 0; gy < rows; gy++) {
			for (int gx = 0; gx < cols; gx++, idx++) {
				if (idx >= num_anchors)
					return dets;
				const float *p = out + (size_t)idx * (size_t)num_attrs;
				const float score = p[4] * p[5 + class_id];
				if (score < score_threshold)
					continue;
				const float cx = (p[0] + (float)gx) * (float)stride;
				const float cy = (p[1] + (float)gy) * (float)stride;
				const float w = std::exp(p[2]) * (float)stride;
				const float h = std::exp(p[3]) * (float)stride;
				Detection d;
				d.box = Rect{(cx - w * 0.5f) / scale, (cy - h * 0.5f) / scale, w / scale, h / scale};
				d.score = score;
				d.cls = SubjectClass::Person;
				dets.push_back(d);
			}
		}
	}
	return dets;
}

} // namespace autoreframe
