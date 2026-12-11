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

#include "tracker.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace autoreframe {

namespace {

struct Candidate {
	size_t track;
	size_t det;
	float cost; /* lower is better */
};

float center_distance(const Rect &a, const Rect &b)
{
	const float dx = a.cx() - b.cx();
	const float dy = a.cy() - b.cy();
	const float size = std::max(std::max(a.w, a.h), 1e-6f);
	return std::sqrt(dx * dx + dy * dy) / size;
}

} // namespace

void Tracker::update(const std::vector<Detection> &dets, double now)
{
	std::vector<Candidate> cands;
	for (size_t t = 0; t < tracks_.size(); t++) {
		for (size_t d = 0; d < dets.size(); d++) {
			if (tracks_[t].det.cls != dets[d].cls)
				continue;
			const float ov = iou(tracks_[t].det.box, dets[d].box);
			if (ov >= cfg_.min_iou) {
				cands.push_back({t, d, 1.0f - ov});
				continue;
			}
			const float dist = center_distance(tracks_[t].det.box, dets[d].box);
			if (dist <= cfg_.max_center_dist) {
				/* Fallback matches always rank after any IoU match. */
				cands.push_back({t, d, 1.0f + dist});
			}
		}
	}
	std::sort(cands.begin(), cands.end(), [](const Candidate &a, const Candidate &b) { return a.cost < b.cost; });

	std::vector<bool> track_used(tracks_.size(), false);
	std::vector<bool> det_used(dets.size(), false);
	for (const Candidate &c : cands) {
		if (track_used[c.track] || det_used[c.det])
			continue;
		track_used[c.track] = true;
		det_used[c.det] = true;
		Track &tr = tracks_[c.track];
		tr.det = dets[c.det];
		tr.last_seen = now;
		tr.hits++;
		if (tr.hits >= cfg_.min_hits)
			tr.confirmed = true;
	}

	for (size_t d = 0; d < dets.size(); d++) {
		if (det_used[d])
			continue;
		Track tr;
		tr.id = next_id_++;
		tr.det = dets[d];
		tr.first_seen = now;
		tr.last_seen = now;
		tr.hits = 1;
		tr.confirmed = tr.hits >= cfg_.min_hits;
		tracks_.push_back(tr);
	}

	tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(),
				     [&](const Track &t) { return now - t.last_seen > cfg_.max_age; }),
		      tracks_.end());
}

void Tracker::reset()
{
	tracks_.clear();
}

std::vector<Track> Tracker::confirmed_tracks() const
{
	std::vector<Track> out;
	for (const Track &t : tracks_)
		if (t.confirmed)
			out.push_back(t);
	return out;
}

} // namespace autoreframe
