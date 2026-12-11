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

#include <vector>

namespace autoreframe {

/* Axis-aligned rectangle. Units depend on context (pixels or normalized 0..1). */
struct Rect {
	float x = 0.0f;
	float y = 0.0f;
	float w = 0.0f;
	float h = 0.0f;

	float cx() const { return x + w * 0.5f; }
	float cy() const { return y + h * 0.5f; }
	float right() const { return x + w; }
	float bottom() const { return y + h; }
	float area() const { return w > 0.0f && h > 0.0f ? w * h : 0.0f; }
};

enum class SubjectClass { Face = 0, Person = 1 };

struct Detection {
	Rect box; /* normalized to the analysed frame (0..1) */
	float score = 0.0f;
	SubjectClass cls = SubjectClass::Face;
};

/* Intersection over union of two rectangles. */
float iou(const Rect &a, const Rect &b);

/* Smallest rectangle containing both a and b. */
Rect union_rect(const Rect &a, const Rect &b);

/* Greedy non-maximum suppression (highest score first). */
std::vector<Detection> nms(std::vector<Detection> dets, float iou_threshold);

} // namespace autoreframe
