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

#include <vector>

namespace autoreframe {

struct Track {
	int id = 0;
	Detection det;          /* last matched detection (normalized coords) */
	double last_seen = 0.0; /* seconds */
	double first_seen = 0.0;
	int hits = 0;
	bool confirmed = false;
};

/*
 * Lightweight multi-object tracker: greedy association by IoU with a
 * centre-distance fallback for fast motion at low detection rates.
 * Detections are assumed to be in normalized frame coordinates.
 */
class Tracker {
public:
	struct Config {
		float min_iou = 0.2f;
		/* Max centre distance (in units of the track box size) for the fallback match. */
		float max_center_dist = 1.0f;
		/* Tracks not matched for longer than this are dropped (seconds). */
		double max_age = 1.0;
		/* Matches needed before a track is reported as confirmed. */
		int min_hits = 2;
	};

	Tracker() = default;
	explicit Tracker(const Config &cfg) : cfg_(cfg) {}

	void set_config(const Config &cfg) { cfg_ = cfg; }
	const Config &config() const { return cfg_; }

	/* Associate a new set of detections taken at time `now` (seconds). */
	void update(const std::vector<Detection> &dets, double now);

	void reset();

	const std::vector<Track> &tracks() const { return tracks_; }
	std::vector<Track> confirmed_tracks() const;

private:
	Config cfg_;
	std::vector<Track> tracks_;
	int next_id_ = 1;
};

} // namespace autoreframe
