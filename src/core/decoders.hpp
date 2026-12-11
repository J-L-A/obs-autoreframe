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

#include "types.hpp"

namespace autoreframe {

/*
 * YuNet (face_detection_yunet_2023mar) raw outputs for strides 8, 16 and 32.
 * cls/obj: [N] scores, bbox: [N, 4] (dx, dy, log w, log h).
 */
struct YuNetOutputs {
	const float *cls[3] = {nullptr, nullptr, nullptr};
	const float *obj[3] = {nullptr, nullptr, nullptr};
	const float *bbox[3] = {nullptr, nullptr, nullptr};
};

/*
 * Decode YuNet outputs. Boxes are returned in source-image pixels, i.e.
 * divided by `scale` (the letterbox scale). No NMS is applied.
 */
std::vector<Detection> decode_yunet(const YuNetOutputs &out, int input_w, int input_h, float scale,
				    float score_threshold);

/*
 * Decode a raw YOLOX output tensor [num_anchors, 5 + num_classes] produced
 * by the official export (decode_in_inference = False) for strides 8, 16
 * and 32. Only `class_id` is kept. Boxes are returned in source pixels.
 */
std::vector<Detection> decode_yolox(const float *out, int num_anchors, int num_attrs, int input_w, int input_h,
				    float scale, float score_threshold, int class_id);

} // namespace autoreframe
