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

#include "framer.hpp"

#include <algorithm>
#include <cmath>

namespace autoreframe {

float smooth_damp(float current, float target, float &velocity, float smooth_time, float dt)
{
	if (dt <= 0.0f)
		return current;
	smooth_time = std::max(0.0001f, smooth_time);
	const float omega = 2.0f / smooth_time;
	const float x = omega * dt;
	const float e = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
	const float change = current - target;
	const float temp = (velocity + omega * change) * dt;
	velocity = (velocity - omega * temp) * e;
	float output = target + (change + temp) * e;
	/* Never overshoot the target. */
	if ((target - current > 0.0f) == (output > target)) {
		output = target;
		velocity = 0.0f;
	}
	return output;
}

Rect Framer::full_crop(float src_w, float src_h, float out_aspect)
{
	if (src_w <= 0.0f || src_h <= 0.0f || out_aspect <= 0.0f)
		return Rect{0.0f, 0.0f, src_w, src_h};
	float w, h;
	if (src_w / src_h > out_aspect) {
		h = src_h;
		w = h * out_aspect;
	} else {
		w = src_w;
		h = w / out_aspect;
	}
	return Rect{(src_w - w) * 0.5f, (src_h - h) * 0.5f, w, h};
}

Rect Framer::clamp_crop(Rect r, float src_w, float src_h)
{
	r.w = std::min(r.w, src_w);
	r.h = std::min(r.h, src_h);
	r.x = std::clamp(r.x, 0.0f, src_w - r.w);
	r.y = std::clamp(r.y, 0.0f, src_h - r.h);
	return r;
}

void Framer::reset()
{
	initialized_ = false;
	has_goal_ = false;
	primary_id_ = 0;
	last_subject_time_ = -1e9;
}

static Rect to_pixels(const Rect &n, float src_w, float src_h)
{
	return Rect{n.x * src_w, n.y * src_h, n.w * src_w, n.h * src_h};
}

static const Track *find_track(const std::vector<Track> &tracks, int id)
{
	if (id == 0)
		return nullptr;
	for (const Track &t : tracks)
		if (t.id == id)
			return &t;
	return nullptr;
}

static float center_dist_sq(const Track &t, float src_w, float src_h)
{
	const Rect b = to_pixels(t.det.box, src_w, src_h);
	const float dx = (b.cx() - src_w * 0.5f) / src_w;
	const float dy = (b.cy() - src_h * 0.5f) / src_h;
	return dx * dx + dy * dy;
}

const Track *Framer::pick_primary(const std::vector<Track> &tracks, float src_w, float src_h)
{
	if (tracks.empty())
		return nullptr;

	const Track *current = find_track(tracks, primary_id_);
	const Track *best = nullptr;

	if (cfg_.mode == MultiSubjectMode::MostCentered) {
		for (const Track &t : tracks)
			if (!best || center_dist_sq(t, src_w, src_h) < center_dist_sq(*best, src_w, src_h))
				best = &t;
		/* Hysteresis: only switch if the new subject is clearly more centred. */
		if (current && best != current) {
			const float d_cur = std::sqrt(center_dist_sq(*current, src_w, src_h));
			const float d_best = std::sqrt(center_dist_sq(*best, src_w, src_h));
			if (d_best > d_cur - 0.08f)
				best = current;
		}
	} else {
		for (const Track &t : tracks)
			if (!best || t.det.box.area() > best->det.box.area())
				best = &t;
		/* Hysteresis: only switch if the new subject is clearly larger. */
		if (current && best != current && best->det.box.area() < current->det.box.area() * 1.3f)
			best = current;
	}

	primary_id_ = best ? best->id : 0;
	return best;
}

int Framer::lock_subject(const std::vector<Track> &tracks, float src_w, float src_h)
{
	const Track *t = find_track(tracks, primary_id_);
	if (!t) {
		for (const Track &c : tracks)
			if (!t || center_dist_sq(c, src_w, src_h) < center_dist_sq(*t, src_w, src_h))
				t = &c;
	}
	if (!t) {
		locked_id_ = 0;
		return 0;
	}
	locked_id_ = t->id;
	locked_last_box_ = t->det.box;
	locked_cls_ = t->det.cls;
	return locked_id_;
}

bool Framer::lock_track(const std::vector<Track> &tracks, int track_id)
{
	const Track *t = find_track(tracks, track_id);
	if (!t)
		return false;
	locked_id_ = t->id;
	locked_last_box_ = t->det.box;
	locked_cls_ = t->det.cls;
	return true;
}

bool Framer::compute_desired(const std::vector<Track> &tracks, float src_w, float src_h, float out_aspect,
			     Rect &desired)
{
	active_ids_.clear();
	if (tracks.empty())
		return false;

	std::vector<const Track *> sel;
	if (locked_id_ != 0) {
		const Track *t = find_track(tracks, locked_id_);
		if (!t) {
			/* Lost the identity: re-acquire the nearest subject of the same class. */
			float best_d = 0.25f;
			for (const Track &c : tracks) {
				if (c.det.cls != locked_cls_)
					continue;
				const float dx = c.det.box.cx() - locked_last_box_.cx();
				const float dy = c.det.box.cy() - locked_last_box_.cy();
				const float d = std::sqrt(dx * dx + dy * dy);
				if (d < best_d) {
					best_d = d;
					t = &c;
				}
			}
			if (t)
				locked_id_ = t->id;
		}
		if (t) {
			locked_last_box_ = t->det.box;
			locked_cls_ = t->det.cls;
			sel.push_back(t);
		}
	} else {
		switch (cfg_.mode) {
		case MultiSubjectMode::FrameAll:
			for (const Track &t : tracks)
				sel.push_back(&t);
			break;
		case MultiSubjectMode::Largest:
		case MultiSubjectMode::MostCentered:
		case MultiSubjectMode::Locked:
			if (const Track *p = pick_primary(tracks, src_w, src_h))
				sel.push_back(p);
			break;
		}
	}

	if (sel.empty())
		return false;

	const Rect full = full_crop(src_w, src_h, out_aspect);
	const float max_h = full.h;
	const float min_h = full.h / std::max(1.0f, cfg_.max_zoom);

	Rect u = to_pixels(sel[0]->det.box, src_w, src_h);
	float required_h = 0.0f;
	bool all_faces = true;
	for (const Track *t : sel) {
		const Rect b = to_pixels(t->det.box, src_w, src_h);
		u = union_rect(u, b);
		const bool face = t->det.cls == SubjectClass::Face;
		all_faces = all_faces && face;
		const float size = std::clamp(face ? cfg_.face_size : cfg_.person_size, 0.05f, 1.0f);
		required_h = std::max(required_h, b.h / size);
		active_ids_.push_back(t->id);
	}
	if (sel.size() > 1)
		required_h = std::max(required_h, u.h / 0.9f);
	required_h = std::max(required_h, u.w * (1.0f + 2.0f * cfg_.side_margin) / out_aspect);

	if (!cfg_.auto_zoom)
		required_h = max_h / std::max(1.0f, cfg_.fixed_zoom);

	const float h = std::clamp(required_h, min_h, max_h);
	const float w = h * out_aspect;
	const float cx = u.cx();
	float cy = u.cy();
	if (all_faces)
		cy += (0.5f - cfg_.face_vertical_pos) * h;

	desired = clamp_crop(Rect{cx - w * 0.5f, cy - h * 0.5f, w, h}, src_w, src_h);
	return true;
}

Rect Framer::update(const std::vector<Track> &tracks, float src_w, float src_h, float out_aspect, double now, float dt)
{
	if (src_w <= 0.0f || src_h <= 0.0f || out_aspect <= 0.0f)
		return crop_;

	if (src_w != last_src_w_ || src_h != last_src_h_ || out_aspect != last_aspect_) {
		last_src_w_ = src_w;
		last_src_h_ = src_h;
		last_aspect_ = out_aspect;
		initialized_ = false;
		has_goal_ = false;
	}

	const Rect full = full_crop(src_w, src_h, out_aspect);
	if (!initialized_) {
		crop_ = full;
		goal_ = full;
		cx_ = {full.cx(), 0.0f};
		cy_ = {full.cy(), 0.0f};
		h_ = {full.h, 0.0f};
		initialized_ = true;
	}

	Rect desired;
	const bool found = compute_desired(tracks, src_w, src_h, out_aspect, desired);
	if (found) {
		last_subject_time_ = now;
		if (!has_goal_) {
			goal_ = desired;
			has_goal_ = true;
		} else {
			/* Dead zone: ignore small movements of the subject. */
			if (std::fabs(desired.cx() - goal_.cx()) > cfg_.dead_zone * goal_.w)
				goal_.x = desired.cx() - goal_.w * 0.5f;
			if (std::fabs(desired.cy() - goal_.cy()) > cfg_.dead_zone * goal_.h)
				goal_.y = desired.cy() - goal_.h * 0.5f;
			if (std::fabs(desired.h - goal_.h) > cfg_.zoom_dead_zone * goal_.h) {
				const float gcx = goal_.cx(), gcy = goal_.cy();
				goal_.w = desired.w;
				goal_.h = desired.h;
				goal_.x = gcx - goal_.w * 0.5f;
				goal_.y = gcy - goal_.h * 0.5f;
			}
			goal_ = clamp_crop(goal_, src_w, src_h);
		}
	} else if (now - last_subject_time_ > (double)cfg_.lost_hold_time) {
		/* Nobody around for a while: return to the wide shot. */
		goal_ = full;
		has_goal_ = false;
	}

	cx_.value = smooth_damp(cx_.value, goal_.cx(), cx_.velocity, cfg_.pan_smooth_time, dt);
	cy_.value = smooth_damp(cy_.value, goal_.cy(), cy_.velocity, cfg_.pan_smooth_time, dt);
	h_.value = smooth_damp(h_.value, goal_.h, h_.velocity, cfg_.zoom_smooth_time, dt);

	const float h = std::clamp(h_.value, 1.0f, full.h);
	const float w = h * out_aspect;
	crop_ = clamp_crop(Rect{cx_.value - w * 0.5f, cy_.value - h * 0.5f, w, h}, src_w, src_h);

	/* Avoid wind-up against the frame edges. */
	if (std::fabs(crop_.cx() - cx_.value) > 0.01f) {
		cx_.value = crop_.cx();
		cx_.velocity = 0.0f;
	}
	if (std::fabs(crop_.cy() - cy_.value) > 0.01f) {
		cy_.value = crop_.cy();
		cy_.velocity = 0.0f;
	}
	return crop_;
}

} // namespace autoreframe
