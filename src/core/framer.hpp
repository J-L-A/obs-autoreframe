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

#include "tracker.hpp"
#include "types.hpp"

#include <vector>

namespace autoreframe {

enum class MultiSubjectMode {
	FrameAll = 0,     /* keep every subject in frame */
	Largest = 1,      /* follow the biggest subject */
	MostCentered = 2, /* follow the subject closest to the frame centre */
	Locked = 3,       /* legacy value (v0.1 betas): same as Largest; locking is now independent of the mode */
};

/* Shape of the camera moves. All of them can be retargeted mid-move without velocity jumps. */
enum class MotionCurve {
	Spring = 0,    /* critically damped spring: natural, gentle start and stop */
	EaseInOut = 1, /* constant acceleration, cruise, constant braking (S-curve) */
	EaseOut = 2,   /* starts at once, slows down exponentially near the target */
	Linear = 3,    /* constant speed with very short ramps (robotic / PTZ look) */
};

/* Ready-made motion styles. Custom keeps the values set by hand. */
enum class MotionPreset { Cinematic = 0, Smooth = 1, Responsive = 2, Fast = 3, Robotic = 4, Custom = 5 };

struct FramingConfig;
/* Fill the curve, timing and dead-zone fields of `cfg` for a preset (no-op for Custom). */
void apply_motion_preset(FramingConfig &cfg, MotionPreset preset);

struct FramingConfig {
	MultiSubjectMode mode = MultiSubjectMode::FrameAll;

	/* Fraction of the crop height a subject box should occupy. */
	float face_size = 0.30f;
	float person_size = 0.85f;
	/* Where the centre of a face sits vertically in the crop (0 = top, 1 = bottom). */
	float face_vertical_pos = 0.40f;
	/* Extra horizontal room around the subject group (fraction of its width). */
	float side_margin = 0.25f;

	/* Zoom limits. max_zoom = 1 disables zooming (pan only, if aspect allows). */
	bool auto_zoom = true;
	float fixed_zoom = 1.5f;
	float max_zoom = 3.0f;

	/* Dead zone as a fraction of the current crop size. */
	float dead_zone = 0.10f;
	/* Relative zoom change needed before the zoom target is updated. */
	float zoom_dead_zone = 0.15f;

	/* Speed curve and approximate time (seconds) of a typical move. */
	MotionCurve curve = MotionCurve::Spring;
	float pan_smooth_time = 0.6f;
	float zoom_smooth_time = 1.0f;

	/* Seconds to hold the last framing after losing every subject. */
	float lost_hold_time = 2.0f;
};

/*
 * Turns tracked subjects into a smoothly moving crop window.
 * All public coordinates are in source pixels.
 */
class Framer {
public:
	void set_config(const FramingConfig &cfg) { cfg_ = cfg; }
	const FramingConfig &config() const { return cfg_; }

	/*
	 * Advance the camera by dt seconds.
	 * tracks: confirmed tracks in normalized coordinates.
	 * src_w/src_h: source size in pixels. out_aspect: output width / height.
	 */
	Rect update(const std::vector<Track> &tracks, float src_w, float src_h, float out_aspect, double now, float dt);

	/* Current crop window (source pixels). */
	const Rect &crop() const { return crop_; }
	/* Track ids currently being framed (for the debug overlay). */
	const std::vector<int> &active_ids() const { return active_ids_; }

	/*
	 * Locking follows one subject whatever the mode is. If its track is lost,
	 * the nearest subject of the same class that appears near its last
	 * position is picked up again.
	 */
	/* Lock onto the most relevant visible subject. Returns the locked id or 0. */
	int lock_subject(const std::vector<Track> &tracks, float src_w, float src_h);
	/* Lock onto a specific visible track. Returns false if it is not visible. */
	bool lock_track(const std::vector<Track> &tracks, int track_id);
	void unlock() { locked_id_ = 0; }
	int locked_id() const { return locked_id_; }

	/* Jump straight to the wide shot on the next update. */
	void reset();

	/* Largest rect with the given aspect ratio that fits in the source, centred. */
	static Rect full_crop(float src_w, float src_h, float out_aspect);

private:
	struct Axis {
		float value = 0.0f;
		float velocity = 0.0f;
	};

	bool compute_desired(const std::vector<Track> &tracks, float src_w, float src_h, float out_aspect,
			     Rect &desired);
	const Track *pick_primary(const std::vector<Track> &tracks, float src_w, float src_h);
	static Rect clamp_crop(Rect r, float src_w, float src_h);

	FramingConfig cfg_;
	Rect crop_;
	Rect goal_;
	Axis cx_, cy_, h_;
	bool initialized_ = false;
	bool has_goal_ = false;
	double last_subject_time_ = -1e9;
	int primary_id_ = 0;
	int locked_id_ = 0;
	Rect locked_last_box_; /* normalized */
	SubjectClass locked_cls_ = SubjectClass::Face;
	float last_src_w_ = 0.0f, last_src_h_ = 0.0f, last_aspect_ = 0.0f;
	std::vector<int> active_ids_;
};

/* Critically damped smoothing (Game Programming Gems 4, "SmoothDamp"). */
float smooth_damp(float current, float target, float &velocity, float smooth_time, float dt);

/*
 * Advance one axis by dt with the given curve. `time` is the duration of a
 * typical move and `ref` its length (a quarter of the frame), which sets the
 * speed and acceleration of the EaseInOut and Linear curves.
 */
float motion_step(MotionCurve curve, float current, float target, float &velocity, float time, float ref, float dt);

} // namespace autoreframe
