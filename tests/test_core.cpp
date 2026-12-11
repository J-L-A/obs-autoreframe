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
#include "framer.hpp"
#include "preprocess.hpp"
#include "tracker.hpp"
#include "types.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace autoreframe;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                                \
	do {                                                                       \
		g_checks++;                                                        \
		if (!(cond)) {                                                     \
			g_failures++;                                              \
			std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		}                                                                  \
	} while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((double)(a) - (double)(b)) <= (eps))

static Track make_track(int id, Rect box, SubjectClass cls = SubjectClass::Face)
{
	Track t;
	t.id = id;
	t.det.box = box;
	t.det.score = 0.9f;
	t.det.cls = cls;
	t.hits = 3;
	t.confirmed = true;
	return t;
}

static void test_geometry()
{
	const Rect a{0, 0, 10, 10};
	const Rect b{5, 5, 10, 10};
	CHECK_NEAR(iou(a, b), 25.0 / 175.0, 1e-5);
	CHECK_NEAR(iou(a, Rect{20, 20, 5, 5}), 0.0, 1e-9);
	const Rect u = union_rect(a, b);
	CHECK_NEAR(u.w, 15, 1e-6);
	CHECK_NEAR(u.h, 15, 1e-6);

	std::vector<Detection> dets(3);
	dets[0].box = {0, 0, 10, 10};
	dets[0].score = 0.5f;
	dets[1].box = {1, 1, 10, 10};
	dets[1].score = 0.9f;
	dets[2].box = {50, 50, 10, 10};
	dets[2].score = 0.7f;
	const std::vector<Detection> kept = nms(dets, 0.3f);
	CHECK(kept.size() == 2);
	CHECK_NEAR(kept[0].score, 0.9, 1e-6);
}

static void test_letterbox()
{
	/* 4x2 image, left half blue (B=255), right half red (R=255). */
	std::vector<uint8_t> img(4 * 2 * 4, 0);
	for (int y = 0; y < 2; y++)
		for (int x = 0; x < 4; x++) {
			uint8_t *p = &img[(size_t)(y * 4 + x) * 4];
			p[x < 2 ? 0 : 2] = 255;
			p[3] = 255;
		}
	std::vector<float> out(3 * 8 * 8);
	const LetterboxInfo info = letterbox_bgra_to_bgr_planar(img.data(), 4, 2, 16, 8, 8, 114.0f, out.data());
	CHECK_NEAR(info.scale, 2.0, 1e-6);
	CHECK(info.resized_w == 8 && info.resized_h == 4);
	CHECK_NEAR(out[0], 255.0, 1e-3);              /* B at (0,0) */
	CHECK_NEAR(out[64 * 2 + 7], 255.0, 1e-3);     /* R at (7,0) */
	CHECK_NEAR(out[7 * 8 + 0], 114.0, 1e-3);      /* padding row */
	CHECK_NEAR(out[64 + 7 * 8 + 7], 114.0, 1e-3); /* padding in G plane */
}

static void test_yolox_decode()
{
	/* 416 input -> 52*52 + 26*26 + 13*13 = 3549 anchors. Put one person at stride 8, cell (10, 20). */
	const int anchors = 3549, attrs = 85;
	std::vector<float> out((size_t)anchors * attrs, 0.0f);
	const int idx = 20 * 52 + 10;
	float *p = &out[(size_t)idx * attrs];
	p[0] = 0.5f;
	p[1] = 0.5f;
	p[2] = std::log(4.0f); /* w = 32 px */
	p[3] = std::log(8.0f); /* h = 64 px */
	p[4] = 0.9f;
	p[5] = 0.9f;
	const std::vector<Detection> d = decode_yolox(out.data(), anchors, attrs, 416, 416, 0.5f, 0.5f, 0);
	CHECK(d.size() == 1);
	if (d.size() == 1) {
		/* centre (84, 164) in model space -> /0.5 -> (168, 328), size 64x128 */
		CHECK_NEAR(d[0].box.cx(), 168.0, 1e-3);
		CHECK_NEAR(d[0].box.cy(), 328.0, 1e-3);
		CHECK_NEAR(d[0].box.w, 64.0, 1e-3);
		CHECK_NEAR(d[0].box.h, 128.0, 1e-3);
		CHECK(d[0].cls == SubjectClass::Person);
	}
}

static void test_yunet_decode()
{
	std::vector<float> cls8(6400, 0.0f), obj8(6400, 0.0f), bbox8(6400 * 4, 0.0f);
	std::vector<float> cls16(1600, 0.0f), obj16(1600, 0.0f), bbox16(1600 * 4, 0.0f);
	std::vector<float> cls32(400, 0.0f), obj32(400, 0.0f), bbox32(400 * 4, 0.0f);
	/* face at stride 16, row 5, col 7 */
	const size_t i = 5 * 40 + 7;
	cls16[i] = 0.81f;
	obj16[i] = 1.0f;
	bbox16[i * 4 + 0] = 0.5f;
	bbox16[i * 4 + 1] = 0.5f;
	bbox16[i * 4 + 2] = std::log(2.0f);
	bbox16[i * 4 + 3] = std::log(3.0f);
	YuNetOutputs yo;
	yo.cls[0] = cls8.data();
	yo.obj[0] = obj8.data();
	yo.bbox[0] = bbox8.data();
	yo.cls[1] = cls16.data();
	yo.obj[1] = obj16.data();
	yo.bbox[1] = bbox16.data();
	yo.cls[2] = cls32.data();
	yo.obj[2] = obj32.data();
	yo.bbox[2] = bbox32.data();
	const std::vector<Detection> d = decode_yunet(yo, 640, 640, 1.0f, 0.6f);
	CHECK(d.size() == 1);
	if (d.size() == 1) {
		CHECK_NEAR(d[0].score, 0.9, 1e-4);
		CHECK_NEAR(d[0].box.cx(), 120.0, 1e-3);
		CHECK_NEAR(d[0].box.cy(), 88.0, 1e-3);
		CHECK_NEAR(d[0].box.w, 32.0, 1e-3);
		CHECK_NEAR(d[0].box.h, 48.0, 1e-3);
	}
}

static void test_tracker()
{
	Tracker::Config cfg;
	cfg.min_hits = 2;
	cfg.max_age = 0.5;
	Tracker tr(cfg);

	Detection a;
	a.box = {0.10f, 0.10f, 0.10f, 0.20f};
	Detection b;
	b.box = {0.70f, 0.10f, 0.10f, 0.20f};

	tr.update({a, b}, 0.0);
	CHECK(tr.tracks().size() == 2);
	CHECK(tr.confirmed_tracks().empty());
	const int id_a = tr.tracks()[0].id;

	/* Both move slightly; identities must be kept. */
	a.box.x += 0.02f;
	b.box.x -= 0.02f;
	tr.update({b, a}, 0.1);
	CHECK(tr.confirmed_tracks().size() == 2);
	bool found_a = false;
	for (const Track &t : tr.tracks())
		if (t.id == id_a)
			found_a = std::fabs(t.det.box.x - a.box.x) < 1e-6f;
	CHECK(found_a);

	/* Fast jump without overlap still matches via centre distance. */
	a.box.x += 0.08f;
	tr.update({a, b}, 0.2);
	CHECK(tr.tracks().size() == 2);

	/* Faces and people never match each other. */
	Detection p = a;
	p.cls = SubjectClass::Person;
	tr.update({p}, 0.3);
	CHECK(tr.tracks().size() == 3);

	/* Old tracks expire. */
	tr.update({}, 1.0);
	CHECK(tr.tracks().empty());
}

static void test_smooth_damp()
{
	float v = 0.0f, x = 0.0f;
	for (int i = 0; i < 600; i++)
		x = smooth_damp(x, 100.0f, v, 0.5f, 1.0f / 60.0f);
	CHECK_NEAR(x, 100.0, 0.01);
	/* Never overshoots. */
	v = 0.0f;
	x = 0.0f;
	float max_x = 0.0f;
	for (int i = 0; i < 600; i++) {
		x = smooth_damp(x, 10.0f, v, 0.1f, 1.0f / 30.0f);
		if (x > max_x)
			max_x = x;
	}
	CHECK(max_x <= 10.0f + 1e-4f);
}

static Rect run_framer(Framer &f, const std::vector<Track> &tracks, float aspect, double &now, int frames)
{
	Rect r;
	for (int i = 0; i < frames; i++) {
		now += 1.0 / 60.0;
		r = f.update(tracks, 1920.0f, 1080.0f, aspect, now, 1.0f / 60.0f);
	}
	return r;
}

static void test_framer_basic()
{
	Framer f;
	FramingConfig cfg;
	cfg.face_size = 0.3f;
	cfg.face_vertical_pos = 0.5f;
	cfg.max_zoom = 4.0f;
	f.set_config(cfg);
	double now = 0.0;

	/* No subjects: full frame. */
	Rect r = run_framer(f, {}, 16.0f / 9.0f, now, 10);
	CHECK_NEAR(r.w, 1920, 0.5);
	CHECK_NEAR(r.h, 1080, 0.5);

	/* One face, 108 px tall (0.1 of height), centred at (0.75, 0.5). */
	const Track face = make_track(1, Rect{0.725f, 0.45f, 0.05f, 0.1f});
	r = run_framer(f, {face}, 16.0f / 9.0f, now, 600);
	CHECK_NEAR(r.h, 360.0, 1.0); /* 108 / 0.3 */
	CHECK_NEAR(r.w, 640.0, 1.5);
	CHECK_NEAR(r.cx(), 1440.0, 1.0);
	CHECK_NEAR(r.cy(), 540.0, 1.0);

	/* Small movement inside the dead zone: the camera stays put. */
	const Track moved = make_track(1, Rect{0.735f, 0.45f, 0.05f, 0.1f}); /* +19 px */
	const Rect r2 = run_framer(f, {moved}, 16.0f / 9.0f, now, 120);
	CHECK_NEAR(r2.cx(), r.cx(), 0.5);

	/* Subject disappears: hold, then go back to the wide shot. */
	const Rect held = run_framer(f, {}, 16.0f / 9.0f, now, 60); /* 1 s < 2 s hold */
	CHECK_NEAR(held.h, r.h, 1.0);
	const Rect wide = run_framer(f, {}, 16.0f / 9.0f, now, 600);
	CHECK_NEAR(wide.h, 1080, 1.0);
}

static void test_framer_vertical_and_clamp()
{
	Framer f;
	FramingConfig cfg;
	cfg.person_size = 0.9f;
	f.set_config(cfg);
	double now = 0.0;

	/* 9:16 output from 16:9 source, person standing at the left edge. */
	const Track person = make_track(4, Rect{0.0f, 0.1f, 0.08f, 0.85f}, SubjectClass::Person);
	const Rect r = run_framer(f, {person}, 9.0f / 16.0f, now, 600);
	CHECK_NEAR(r.h, 1020, 1.0); /* 918 px person at 90% */
	CHECK_NEAR(r.w, 573.75, 1.0);
	CHECK(r.x >= 0.0f);
	CHECK_NEAR(r.x, 0.0, 0.5); /* clamped to the left edge */
}

static void test_framer_modes()
{
	const Track small_left = make_track(1, Rect{0.10f, 0.40f, 0.05f, 0.10f});
	const Track big_right = make_track(2, Rect{0.80f, 0.40f, 0.08f, 0.16f});
	const Track centre = make_track(3, Rect{0.48f, 0.45f, 0.04f, 0.08f});
	const std::vector<Track> all{small_left, big_right, centre};

	FramingConfig cfg;
	double now = 0.0;

	cfg.mode = MultiSubjectMode::FrameAll;
	Framer f_all;
	f_all.set_config(cfg);
	Rect r = run_framer(f_all, all, 16.0f / 9.0f, now, 600);
	CHECK(r.x <= 0.10f * 1920.0f && r.right() >= 0.88f * 1920.0f);
	CHECK(f_all.active_ids().size() == 3);

	cfg.mode = MultiSubjectMode::Largest;
	Framer f_large;
	f_large.set_config(cfg);
	run_framer(f_large, all, 16.0f / 9.0f, now, 10);
	CHECK(f_large.active_ids().size() == 1 && f_large.active_ids()[0] == 2);

	cfg.mode = MultiSubjectMode::MostCentered;
	Framer f_centre;
	f_centre.set_config(cfg);
	run_framer(f_centre, all, 16.0f / 9.0f, now, 10);
	CHECK(f_centre.active_ids().size() == 1 && f_centre.active_ids()[0] == 3);

	/* Locked: lock on the left subject, then its id changes (re-acquire nearby). */
	cfg.mode = MultiSubjectMode::Locked;
	Framer f_lock;
	f_lock.set_config(cfg);
	run_framer(f_lock, {small_left}, 16.0f / 9.0f, now, 10);
	CHECK(f_lock.lock_subject({small_left}, 1920, 1080) == 1);
	run_framer(f_lock, all, 16.0f / 9.0f, now, 10);
	CHECK(f_lock.active_ids().size() == 1 && f_lock.active_ids()[0] == 1);
	Track reborn = make_track(9, Rect{0.11f, 0.40f, 0.05f, 0.10f});
	run_framer(f_lock, {reborn, big_right}, 16.0f / 9.0f, now, 10);
	CHECK(f_lock.locked_id() == 9);
}

static void test_framer_lock_overrides_mode()
{
	const Track left = make_track(1, Rect{0.10f, 0.40f, 0.05f, 0.10f});
	const Track right = make_track(2, Rect{0.80f, 0.40f, 0.05f, 0.10f});
	FramingConfig cfg;
	cfg.mode = MultiSubjectMode::FrameAll;
	Framer f;
	f.set_config(cfg);
	double now = 0.0;

	run_framer(f, {left, right}, 16.0f / 9.0f, now, 10);
	CHECK(f.active_ids().size() == 2);

	/* Pick the right-hand person from the list: only they are framed. */
	CHECK(f.lock_track({left, right}, 2));
	const Rect r = run_framer(f, {left, right}, 16.0f / 9.0f, now, 600);
	CHECK(f.active_ids().size() == 1 && f.active_ids()[0] == 2);
	CHECK(r.x > 0.5f * 1920.0f);

	/* Locking someone who is not visible fails and keeps the current lock. */
	CHECK(!f.lock_track({left, right}, 42));
	CHECK(f.locked_id() == 2);

	/* Releasing goes back to the mode (everyone in frame). */
	f.unlock();
	run_framer(f, {left, right}, 16.0f / 9.0f, now, 10);
	CHECK(f.active_ids().size() == 2);
}

static void test_motion_curves()
{
	const MotionCurve curves[] = {MotionCurve::Spring, MotionCurve::EaseInOut, MotionCurve::EaseOut,
				      MotionCurve::Linear};
	const float dt = 1.0f / 60.0f;
	for (MotionCurve c : curves) {
		/* Reaches the target without overshooting. */
		float x = 0.0f, v = 0.0f, max_x = 0.0f;
		for (int i = 0; i < 600; i++) {
			x = motion_step(c, x, 480.0f, v, 1.0f, 480.0f, dt);
			max_x = std::max(max_x, x);
		}
		CHECK_NEAR(x, 480.0, 0.5);
		CHECK(max_x <= 480.0f + 1e-3f);

		/* Retarget backwards mid-move: position stays continuous, no teleport. */
		x = 0.0f;
		v = 0.0f;
		for (int i = 0; i < 20; i++)
			x = motion_step(c, x, 480.0f, v, 1.0f, 480.0f, dt);
		float prev = x, max_step = 0.0f;
		for (int i = 0; i < 600; i++) {
			x = motion_step(c, x, 0.0f, v, 1.0f, 480.0f, dt);
			max_step = std::max(max_step, std::fabs(x - prev));
			prev = x;
		}
		CHECK_NEAR(x, 0.0, 0.5);
		CHECK(max_step < 480.0f * 0.2f);
	}

	/* EaseInOut never changes speed faster than its acceleration limit. */
	{
		float x = 0.0f, v = 0.0f, prev_v = 0.0f, max_dv = 0.0f;
		const float accel = 4.0f * 480.0f / (1.0f * 1.0f);
		for (int i = 0; i < 30; i++) {
			x = motion_step(MotionCurve::EaseInOut, x, 480.0f, v, 1.0f, 480.0f, dt);
			max_dv = std::max(max_dv, std::fabs(v - prev_v));
			prev_v = v;
		}
		for (int i = 0; i < 300; i++) {
			x = motion_step(MotionCurve::EaseInOut, x, -480.0f, v, 1.0f, 480.0f, dt);
			max_dv = std::max(max_dv, std::fabs(v - prev_v));
			prev_v = v;
		}
		CHECK(max_dv <= accel * dt * 1.01f);
	}

	/* Presets are ordered from fastest to slowest. */
	const MotionPreset order[] = {MotionPreset::Fast, MotionPreset::Responsive, MotionPreset::Robotic,
				      MotionPreset::Smooth, MotionPreset::Cinematic};
	float last_t = 0.0f;
	for (MotionPreset p : order) {
		FramingConfig cfg;
		apply_motion_preset(cfg, p);
		float x = 0.0f, v = 0.0f, t = 0.0f;
		while (x < 0.95f * 480.0f && t < 10.0f) {
			x = motion_step(cfg.curve, x, 480.0f, v, cfg.pan_smooth_time, 480.0f, dt);
			t += dt;
		}
		CHECK(t > last_t);
		last_t = t;
	}

	/* Custom keeps hand-set values. */
	FramingConfig custom;
	custom.pan_smooth_time = 3.3f;
	custom.curve = MotionCurve::Linear;
	apply_motion_preset(custom, MotionPreset::Custom);
	CHECK_NEAR(custom.pan_smooth_time, 3.3, 1e-6);
	CHECK(custom.curve == MotionCurve::Linear);
}

int main()
{
	test_motion_curves();
	test_framer_lock_overrides_mode();
	test_geometry();
	test_letterbox();
	test_yolox_decode();
	test_yunet_decode();
	test_tracker();
	test_smooth_damp();
	test_framer_basic();
	test_framer_vertical_and_clamp();
	test_framer_modes();
	std::printf("%d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
