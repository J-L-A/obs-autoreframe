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

#include "types.hpp"

#include <algorithm>

namespace autoreframe {

float iou(const Rect &a, const Rect &b)
{
	const float ix = std::max(0.0f, std::min(a.right(), b.right()) - std::max(a.x, b.x));
	const float iy = std::max(0.0f, std::min(a.bottom(), b.bottom()) - std::max(a.y, b.y));
	const float inter = ix * iy;
	const float uni = a.area() + b.area() - inter;
	return uni > 0.0f ? inter / uni : 0.0f;
}

Rect union_rect(const Rect &a, const Rect &b)
{
	const float x0 = std::min(a.x, b.x);
	const float y0 = std::min(a.y, b.y);
	const float x1 = std::max(a.right(), b.right());
	const float y1 = std::max(a.bottom(), b.bottom());
	return Rect{x0, y0, x1 - x0, y1 - y0};
}

std::vector<Detection> nms(std::vector<Detection> dets, float iou_threshold)
{
	std::sort(dets.begin(), dets.end(), [](const Detection &a, const Detection &b) { return a.score > b.score; });

	std::vector<Detection> keep;
	keep.reserve(dets.size());
	for (const Detection &d : dets) {
		bool suppressed = false;
		for (const Detection &k : keep) {
			if (k.cls == d.cls && iou(k.box, d.box) > iou_threshold) {
				suppressed = true;
				break;
			}
		}
		if (!suppressed)
			keep.push_back(d);
	}
	return keep;
}

} // namespace autoreframe
