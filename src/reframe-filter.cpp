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

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "reframe-filter.h"

#include "core/framer.hpp"
#include "core/tracker.hpp"
#include "inference-worker.hpp"
#include "live-state.hpp"

#include <obs-module.h>
#include <graphics/graphics.h>
#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <util/platform.h>
#include <plugin-support.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using namespace autoreframe;

/* ---- settings keys ------------------------------------------------------ */

#define S_ENABLED "enabled"
#define S_DETECT_MODE "detect_mode"
#define S_MULTI_MODE "multi_mode"
#define S_TARGET "target_subject" /* track id to follow, 0 = everyone (use the mode) */
#define S_REFRESH "refresh_subjects"
#define S_ASPECT "aspect"
#define S_FACE_SIZE "face_size"
#define S_PERSON_SIZE "person_size"
#define S_FACE_VPOS "face_vertical_pos"
#define S_AUTO_ZOOM "auto_zoom"
#define S_FIXED_ZOOM "fixed_zoom"
#define S_MAX_ZOOM "max_zoom"
#define S_PAN_SMOOTH "pan_smooth_time"
#define S_ZOOM_SMOOTH "zoom_smooth_time"
#define S_DEAD_ZONE "dead_zone"
#define S_LOST_HOLD "lost_hold_time"
#define S_MOTION_PRESET "motion_preset"
#define S_CURVE "motion_curve"
#define S_DETECT_FPS "detect_fps"
#define S_FACE_THRESHOLD "face_threshold"
#define S_PERSON_THRESHOLD "person_threshold"
#define S_DEVICE "device"
#define S_THREADS "threads"
#define S_DEBUG "debug_view" /* the "Preview" selector */
#define S_STATUS "status"

#define T(x) obs_module_text(x)

enum AspectChoice { ASPECT_SOURCE = 0, ASPECT_16_9, ASPECT_9_16, ASPECT_1_1, ASPECT_4_3, ASPECT_4_5, ASPECT_21_9 };
/* What the filter shows. Anything but DEBUG_OFF is a local analysis view only. */
enum DebugView { DEBUG_OFF = 0, DEBUG_BOXES = 1, DEBUG_FULL_FRAME = 2 };

/* Longest side of the frame copied to the CPU for detection. */
static const uint32_t kCaptureMaxSide = 640;

struct OverlayBox {
	Rect box; /* normalized */
	int label;
	bool active;
	bool locked;
};

struct reframe_filter {
	obs_source_t *source = nullptr;

	/* GPU resources (graphics thread only) */
	gs_effect_t *effect = nullptr;
	gs_eparam_t *param_mul = nullptr;
	gs_eparam_t *param_add = nullptr;
	gs_texrender_t *capture_tr = nullptr;
	gs_stagesurf_t *stage = nullptr;
	uint32_t stage_w = 0, stage_h = 0;
	bool staged = false;
	double staged_time = 0.0;
	double last_capture = -1e9;

	std::unique_ptr<InferenceWorker> worker;

	/* Shared between the graphics thread and UI/hotkey threads. */
	std::mutex mutex;
	Tracker tracker;
	Framer framer;
	Rect crop;
	std::vector<OverlayBox> overlay;
	bool lock_requested = false;
	bool unlock_requested = false;

	/* Subject chooser: short on-screen numbers for tracks, and the list shown in the properties. */
	struct VisibleSubject {
		int id;
		int label;
		float cx; /* normalized horizontal centre */
	};
	std::map<int, int> labels; /* track id -> number shown on screen */
	std::vector<VisibleSubject> visible;
	bool target_pending = false;
	int target_requested = 0;
	int target_synced = -1; /* value last written to the settings */

	/* settings */
	bool enabled = true;
	int aspect = ASPECT_SOURCE;
	int debug = DEBUG_OFF;
	int detect_fps = 10;
	DetectMode detect_mode = DetectMode::Faces;

	double now = 0.0;
	uint32_t src_w = 0, src_h = 0;

	obs_hotkey_id hk_toggle = OBS_INVALID_HOTKEY_ID;
	obs_hotkey_id hk_lock = OBS_INVALID_HOTKEY_ID;
	obs_hotkey_id hk_unlock = OBS_INVALID_HOTKEY_ID;

	/* One hotkey per motion style. */
	struct PresetHotkey {
		reframe_filter *filter = nullptr;
		MotionPreset preset = MotionPreset::Smooth;
		obs_hotkey_id id = OBS_INVALID_HOTKEY_ID;
	};
	PresetHotkey preset_hotkeys[5];
};

/* ---- helpers ------------------------------------------------------------ */

static float aspect_value(int choice, uint32_t src_w, uint32_t src_h)
{
	switch (choice) {
	case ASPECT_16_9:
		return 16.0f / 9.0f;
	case ASPECT_9_16:
		return 9.0f / 16.0f;
	case ASPECT_1_1:
		return 1.0f;
	case ASPECT_4_3:
		return 4.0f / 3.0f;
	case ASPECT_4_5:
		return 4.0f / 5.0f;
	case ASPECT_21_9:
		return 21.0f / 9.0f;
	default:
		return src_h ? (float)src_w / (float)src_h : 16.0f / 9.0f;
	}
}

/*
 * The view actually rendered. Analysis views are never sent to a stream,
 * recording, virtual camera or replay buffer: while any of those is active
 * the filter always renders the clean result.
 */
static int view_mode(const reframe_filter *f)
{
	return live_output_active() ? DEBUG_OFF : f->debug;
}

/* Size of the reframed result: the largest rectangle of the chosen aspect ratio that fits the source. */
static void result_size(const reframe_filter *f, uint32_t src_w, uint32_t src_h, uint32_t &out_w, uint32_t &out_h)
{
	if (!src_w || !src_h || f->aspect == ASPECT_SOURCE) {
		out_w = src_w;
		out_h = src_h;
		return;
	}
	const Rect full = Framer::full_crop((float)src_w, (float)src_h, aspect_value(f->aspect, src_w, src_h));
	out_w = std::max<uint32_t>(2, (uint32_t)std::lround(full.w / 2.0f) * 2);
	out_h = std::max<uint32_t>(2, (uint32_t)std::lround(full.h / 2.0f) * 2);
	out_w = std::min(out_w, src_w);
	out_h = std::min(out_h, src_h);
}

/* Size of what the filter renders: the whole source in the analysis view, the result otherwise. */
static void output_size(const reframe_filter *f, uint32_t src_w, uint32_t src_h, uint32_t &out_w, uint32_t &out_h)
{
	if (view_mode(f) == DEBUG_FULL_FRAME) {
		out_w = src_w;
		out_h = src_h;
		return;
	}
	result_size(f, src_w, src_h, out_w, out_h);
}

static void source_size(reframe_filter *f, uint32_t &w, uint32_t &h)
{
	obs_source_t *target = obs_filter_get_target(f->source);
	w = target ? obs_source_get_base_width(target) : 0;
	h = target ? obs_source_get_base_height(target) : 0;
}

static std::string module_library_dir()
{
	const char *bin = obs_get_module_binary_path(obs_current_module());
	std::string dir = bin ? bin : "";
	const size_t slash = dir.find_last_of("/\\");
	return slash == std::string::npos ? std::string(".") : dir.substr(0, slash);
}

static std::string module_models_dir()
{
	char *path = obs_module_file("models");
	std::string dir = path ? path : "";
	bfree(path);
	return dir;
}

/* ---- obs_source_info callbacks ------------------------------------------ */

static const char *reframe_get_name(void *)
{
	return T("AutoReframe");
}

static void reframe_update(void *data, obs_data_t *settings)
{
	auto *f = static_cast<reframe_filter *>(data);

	FramingConfig fc;
	fc.mode = (MultiSubjectMode)obs_data_get_int(settings, S_MULTI_MODE);
	fc.face_size = (float)obs_data_get_int(settings, S_FACE_SIZE) / 100.0f;
	fc.person_size = (float)obs_data_get_int(settings, S_PERSON_SIZE) / 100.0f;
	fc.face_vertical_pos = (float)obs_data_get_int(settings, S_FACE_VPOS) / 100.0f;
	fc.auto_zoom = obs_data_get_bool(settings, S_AUTO_ZOOM);
	fc.fixed_zoom = (float)obs_data_get_double(settings, S_FIXED_ZOOM);
	fc.max_zoom = (float)obs_data_get_double(settings, S_MAX_ZOOM);
	fc.pan_smooth_time = (float)obs_data_get_double(settings, S_PAN_SMOOTH);
	fc.zoom_smooth_time = (float)obs_data_get_double(settings, S_ZOOM_SMOOTH);
	fc.dead_zone = (float)obs_data_get_int(settings, S_DEAD_ZONE) / 100.0f;
	fc.lost_hold_time = (float)obs_data_get_double(settings, S_LOST_HOLD);
	fc.curve = (MotionCurve)obs_data_get_int(settings, S_CURVE);
	apply_motion_preset(fc, (MotionPreset)obs_data_get_int(settings, S_MOTION_PRESET));

	WorkerConfig wc;
	wc.mode = (DetectMode)obs_data_get_int(settings, S_DETECT_MODE);
	wc.device = (Device)obs_data_get_int(settings, S_DEVICE);
	wc.threads = (int)obs_data_get_int(settings, S_THREADS);
	wc.face_threshold = (float)obs_data_get_double(settings, S_FACE_THRESHOLD);
	wc.person_threshold = (float)obs_data_get_double(settings, S_PERSON_THRESHOLD);
	wc.models_dir = module_models_dir();
	wc.library_dir = module_library_dir();

	{
		std::lock_guard<std::mutex> lock(f->mutex);
		if (wc.mode != f->detect_mode) {
			f->tracker.reset();
			f->framer.unlock();
		}
		f->framer.set_config(fc);
		f->enabled = obs_data_get_bool(settings, S_ENABLED);
		f->aspect = (int)obs_data_get_int(settings, S_ASPECT);
		f->debug = (int)obs_data_get_int(settings, S_DEBUG);
		f->detect_fps = std::clamp((int)obs_data_get_int(settings, S_DETECT_FPS), 1, 60);
		f->detect_mode = wc.mode;

		const int target = (int)obs_data_get_int(settings, S_TARGET);
		if (target != f->framer.locked_id()) {
			f->target_requested = target;
			f->target_pending = true;
		}
	}
	f->worker->configure(wc);
}

static void reframe_defaults(obs_data_t *settings)
{
	obs_data_set_default_bool(settings, S_ENABLED, true);
	obs_data_set_default_int(settings, S_DETECT_MODE, (int)DetectMode::Faces);
	obs_data_set_default_int(settings, S_MULTI_MODE, (int)MultiSubjectMode::FrameAll);
	obs_data_set_default_int(settings, S_ASPECT, ASPECT_SOURCE);
	obs_data_set_default_int(settings, S_FACE_SIZE, 30);
	obs_data_set_default_int(settings, S_PERSON_SIZE, 85);
	obs_data_set_default_int(settings, S_FACE_VPOS, 40);
	obs_data_set_default_bool(settings, S_AUTO_ZOOM, true);
	obs_data_set_default_double(settings, S_FIXED_ZOOM, 1.5);
	obs_data_set_default_double(settings, S_MAX_ZOOM, 3.0);
	obs_data_set_default_double(settings, S_PAN_SMOOTH, 0.6);
	obs_data_set_default_double(settings, S_ZOOM_SMOOTH, 1.0);
	obs_data_set_default_int(settings, S_DEAD_ZONE, 10);
	obs_data_set_default_double(settings, S_LOST_HOLD, 2.0);
	obs_data_set_default_int(settings, S_MOTION_PRESET, (int)MotionPreset::Smooth);
	obs_data_set_default_int(settings, S_CURVE, (int)MotionCurve::Spring);
	obs_data_set_default_int(settings, S_DETECT_FPS, 10);
	obs_data_set_default_double(settings, S_FACE_THRESHOLD, 0.6);
	obs_data_set_default_double(settings, S_PERSON_THRESHOLD, 0.45);
	obs_data_set_default_int(settings, S_DEVICE, (int)Device::Auto);
	obs_data_set_default_int(settings, S_THREADS, 2);
	obs_data_set_default_int(settings, S_DEBUG, DEBUG_FULL_FRAME);
}

/*
 * Presets hide the manual motion controls and copy their values into them,
 * so switching to "Custom" starts from the style that was in use.
 */
static bool motion_preset_modified(obs_properties_t *props, obs_property_t *, obs_data_t *settings)
{
	const auto preset = (MotionPreset)obs_data_get_int(settings, S_MOTION_PRESET);
	const bool custom = preset == MotionPreset::Custom;
	if (!custom) {
		FramingConfig fc;
		apply_motion_preset(fc, preset);
		obs_data_set_int(settings, S_CURVE, (int)fc.curve);
		obs_data_set_double(settings, S_PAN_SMOOTH, fc.pan_smooth_time);
		obs_data_set_double(settings, S_ZOOM_SMOOTH, fc.zoom_smooth_time);
		obs_data_set_int(settings, S_DEAD_ZONE, (int)std::lround(fc.dead_zone * 100.0f));
	}
	obs_property_set_visible(obs_properties_get(props, S_CURVE), custom);
	obs_property_set_visible(obs_properties_get(props, S_PAN_SMOOTH), custom);
	obs_property_set_visible(obs_properties_get(props, S_ZOOM_SMOOTH), custom);
	obs_property_set_visible(obs_properties_get(props, S_DEAD_ZONE), custom);
	return true;
}

static bool auto_zoom_modified(obs_properties_t *props, obs_property_t *, obs_data_t *settings)
{
	const bool autoz = obs_data_get_bool(settings, S_AUTO_ZOOM);
	obs_property_set_visible(obs_properties_get(props, S_FIXED_ZOOM), !autoz);
	obs_property_set_visible(obs_properties_get(props, S_MAX_ZOOM), autoz);
	obs_property_set_visible(obs_properties_get(props, S_FACE_SIZE), autoz);
	obs_property_set_visible(obs_properties_get(props, S_PERSON_SIZE), autoz);
	return true;
}

static bool refresh_clicked(obs_properties_t *, obs_property_t *, void *)
{
	return true; /* rebuild the properties so the subject list is current */
}

static const char *position_text(float cx)
{
	if (cx < 1.0f / 3.0f)
		return T("Target.Left");
	if (cx > 2.0f / 3.0f)
		return T("Target.Right");
	return T("Target.Center");
}

static void add_subject_list(obs_properties_t *props, reframe_filter *f)
{
	obs_property_t *p =
		obs_properties_add_list(props, S_TARGET, T("Target"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Target.All"), 0);
	obs_property_set_long_description(p, T("Target.Help"));

	std::vector<reframe_filter::VisibleSubject> visible;
	int locked = 0;
	if (f) {
		std::lock_guard<std::mutex> lock(f->mutex);
		visible = f->visible;
		locked = f->framer.locked_id();
	}
	bool locked_listed = false;
	char text[256];
	for (const auto &v : visible) {
		snprintf(text, sizeof(text), "%s %d (%s)", T("Target.Person"), v.label, position_text(v.cx));
		obs_property_list_add_int(p, text, v.id);
		locked_listed = locked_listed || v.id == locked;
	}
	if (locked && !locked_listed)
		obs_property_list_add_int(p, T("Target.Lost"), locked);

	obs_properties_add_button2(props, S_REFRESH, T("Target.Refresh"), refresh_clicked, f);
}

static bool lock_clicked(obs_properties_t *, obs_property_t *, void *data)
{
	auto *f = static_cast<reframe_filter *>(data);
	if (!f)
		return false;
	std::lock_guard<std::mutex> lock(f->mutex);
	f->lock_requested = true;
	return false;
}

static bool unlock_clicked(obs_properties_t *, obs_property_t *, void *data)
{
	auto *f = static_cast<reframe_filter *>(data);
	if (!f)
		return false;
	std::lock_guard<std::mutex> lock(f->mutex);
	f->unlock_requested = true;
	return false;
}

static obs_properties_t *reframe_properties(void *data)
{
	auto *f = static_cast<reframe_filter *>(data);
	obs_properties_t *props = obs_properties_create();

	const std::string status = f && f->worker ? f->worker->status() : std::string();
	obs_property_t *st = obs_properties_add_text(props, S_STATUS, status.c_str(), OBS_TEXT_INFO);
	obs_property_text_set_info_type(st, status.rfind("Error", 0) == 0 ? OBS_TEXT_INFO_ERROR : OBS_TEXT_INFO_NORMAL);

	add_subject_list(props, f);

	obs_property_t *p =
		obs_properties_add_list(props, S_DEBUG, T("Preview"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Preview.Analysis"), DEBUG_FULL_FRAME);
	obs_property_list_add_int(p, T("Preview.ResultBoxes"), DEBUG_BOXES);
	obs_property_list_add_int(p, T("Preview.Result"), DEBUG_OFF);
	obs_property_set_long_description(p, T("Preview.Help"));
	if (live_output_active()) {
		obs_property_t *live =
			obs_properties_add_text(props, "live_notice", T("Preview.LiveNotice"), OBS_TEXT_INFO);
		obs_property_text_set_info_type(live, OBS_TEXT_INFO_WARNING);
	}

	p = obs_properties_add_list(props, S_MOTION_PRESET, T("MotionPreset"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("MotionPreset.Cinematic"), (int)MotionPreset::Cinematic);
	obs_property_list_add_int(p, T("MotionPreset.Smooth"), (int)MotionPreset::Smooth);
	obs_property_list_add_int(p, T("MotionPreset.Responsive"), (int)MotionPreset::Responsive);
	obs_property_list_add_int(p, T("MotionPreset.Fast"), (int)MotionPreset::Fast);
	obs_property_list_add_int(p, T("MotionPreset.Robotic"), (int)MotionPreset::Robotic);
	obs_property_list_add_int(p, T("MotionPreset.Custom"), (int)MotionPreset::Custom);
	obs_property_set_long_description(p, T("MotionPreset.Help"));
	obs_property_set_modified_callback(p, motion_preset_modified);

	obs_properties_add_bool(props, S_ENABLED, T("Enabled"));

	p = obs_properties_add_list(props, S_DETECT_MODE, T("DetectMode"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("DetectMode.Faces"), (int)DetectMode::Faces);
	obs_property_list_add_int(p, T("DetectMode.People"), (int)DetectMode::People);
	obs_property_list_add_int(p, T("DetectMode.FacesThenPeople"), (int)DetectMode::FacesThenPeople);

	p = obs_properties_add_list(props, S_MULTI_MODE, T("MultiMode"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("MultiMode.FrameAll"), (int)MultiSubjectMode::FrameAll);
	obs_property_list_add_int(p, T("MultiMode.Largest"), (int)MultiSubjectMode::Largest);
	obs_property_list_add_int(p, T("MultiMode.MostCentered"), (int)MultiSubjectMode::MostCentered);

	p = obs_properties_add_list(props, S_ASPECT, T("Aspect"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Aspect.Source"), ASPECT_SOURCE);
	obs_property_list_add_int(p, "16:9", ASPECT_16_9);
	obs_property_list_add_int(p, T("Aspect.9_16"), ASPECT_9_16);
	obs_property_list_add_int(p, "1:1", ASPECT_1_1);
	obs_property_list_add_int(p, "4:3", ASPECT_4_3);
	obs_property_list_add_int(p, "4:5", ASPECT_4_5);
	obs_property_list_add_int(p, "21:9", ASPECT_21_9);

	/* Framing */
	obs_properties_t *framing = obs_properties_create();
	p = obs_properties_add_bool(framing, S_AUTO_ZOOM, T("AutoZoom"));
	obs_property_set_modified_callback(p, auto_zoom_modified);
	p = obs_properties_add_int_slider(framing, S_FACE_SIZE, T("FaceSize"), 5, 90, 1);
	obs_property_int_set_suffix(p, "%");
	p = obs_properties_add_int_slider(framing, S_PERSON_SIZE, T("PersonSize"), 20, 100, 1);
	obs_property_int_set_suffix(p, "%");
	p = obs_properties_add_float_slider(framing, S_MAX_ZOOM, T("MaxZoom"), 1.0, 8.0, 0.1);
	obs_property_float_set_suffix(p, "x");
	p = obs_properties_add_float_slider(framing, S_FIXED_ZOOM, T("FixedZoom"), 1.0, 8.0, 0.1);
	obs_property_float_set_suffix(p, "x");
	p = obs_properties_add_int_slider(framing, S_FACE_VPOS, T("FaceVerticalPos"), 15, 70, 1);
	obs_property_int_set_suffix(p, "%");
	obs_properties_add_group(props, "group_framing", T("Group.Framing"), OBS_GROUP_NORMAL, framing);

	/* Motion */
	obs_properties_t *motion = obs_properties_create();
	p = obs_properties_add_list(motion, S_CURVE, T("Curve"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Curve.Spring"), (int)MotionCurve::Spring);
	obs_property_list_add_int(p, T("Curve.EaseInOut"), (int)MotionCurve::EaseInOut);
	obs_property_list_add_int(p, T("Curve.EaseOut"), (int)MotionCurve::EaseOut);
	obs_property_list_add_int(p, T("Curve.Linear"), (int)MotionCurve::Linear);
	p = obs_properties_add_float_slider(motion, S_PAN_SMOOTH, T("PanSmooth"), 0.05, 4.0, 0.05);
	obs_property_float_set_suffix(p, " s");
	p = obs_properties_add_float_slider(motion, S_ZOOM_SMOOTH, T("ZoomSmooth"), 0.05, 4.0, 0.05);
	obs_property_float_set_suffix(p, " s");
	p = obs_properties_add_int_slider(motion, S_DEAD_ZONE, T("DeadZone"), 0, 40, 1);
	obs_property_int_set_suffix(p, "%");
	p = obs_properties_add_float_slider(motion, S_LOST_HOLD, T("LostHold"), 0.0, 10.0, 0.1);
	obs_property_float_set_suffix(p, " s");
	obs_properties_add_group(props, "group_motion", T("Group.Motion"), OBS_GROUP_NORMAL, motion);

	/* Detection */
	obs_properties_t *det = obs_properties_create();
	p = obs_properties_add_int_slider(det, S_DETECT_FPS, T("DetectFps"), 1, 30, 1);
	obs_property_int_set_suffix(p, " fps");
	obs_properties_add_float_slider(det, S_FACE_THRESHOLD, T("FaceThreshold"), 0.3, 0.95, 0.01);
	obs_properties_add_float_slider(det, S_PERSON_THRESHOLD, T("PersonThreshold"), 0.2, 0.95, 0.01);
	p = obs_properties_add_list(det, S_DEVICE, T("Device"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Device.Auto"), (int)Device::Auto);
	obs_property_list_add_int(p, T("Device.CPU"), (int)Device::CPU);
#if defined(__APPLE__)
	obs_property_list_add_int(p, T("Device.GPU.CoreML"), (int)Device::GPU);
#elif defined(_WIN32)
	obs_property_list_add_int(p, T("Device.GPU.DirectML"), (int)Device::GPU);
#endif
	obs_properties_add_int_slider(det, S_THREADS, T("Threads"), 1, 8, 1);
	obs_properties_add_group(props, "group_detection", T("Group.Detection"), OBS_GROUP_NORMAL, det);

	return props;
}

static void hotkey_toggle(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (!pressed)
		return;
	auto *f = static_cast<reframe_filter *>(data);
	obs_data_t *settings = obs_source_get_settings(f->source);
	const bool enabled = !obs_data_get_bool(settings, S_ENABLED);
	obs_data_set_bool(settings, S_ENABLED, enabled);
	obs_data_release(settings);
	std::lock_guard<std::mutex> lock(f->mutex);
	f->enabled = enabled;
}

static void hotkey_lock(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed)
		lock_clicked(nullptr, nullptr, data);
}

static void hotkey_unlock(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed)
		unlock_clicked(nullptr, nullptr, data);
}

static void hotkey_preset(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (!pressed)
		return;
	auto *hk = static_cast<reframe_filter::PresetHotkey *>(data);
	obs_data_t *upd = obs_data_create();
	obs_data_set_int(upd, S_MOTION_PRESET, (int)hk->preset);
	obs_source_update(hk->filter->source, upd); /* stores the setting and calls update() */
	obs_data_release(upd);
}

static void *reframe_create(obs_data_t *settings, obs_source_t *source)
{
	auto *f = new reframe_filter();
	f->source = source;
	f->worker = std::make_unique<InferenceWorker>();

	char *effect_path = obs_module_file("effects/reframe.effect");
	obs_enter_graphics();
	f->effect = gs_effect_create_from_file(effect_path, nullptr);
	if (f->effect) {
		f->param_mul = gs_effect_get_param_by_name(f->effect, "mul_val");
		f->param_add = gs_effect_get_param_by_name(f->effect, "add_val");
	}
	obs_leave_graphics();
	if (!f->effect)
		obs_log(LOG_ERROR, "could not load effect '%s'", effect_path ? effect_path : "(null)");
	bfree(effect_path);

	f->hk_toggle = obs_hotkey_register_source(source, "AutoReframe.Toggle", T("Hotkey.Toggle"), hotkey_toggle, f);
	f->hk_lock = obs_hotkey_register_source(source, "AutoReframe.Lock", T("Hotkey.Lock"), hotkey_lock, f);
	f->hk_unlock = obs_hotkey_register_source(source, "AutoReframe.Unlock", T("Hotkey.Unlock"), hotkey_unlock, f);

	static const struct {
		MotionPreset preset;
		const char *name;
		const char *text;
	} kPresetKeys[5] = {
		{MotionPreset::Cinematic, "AutoReframe.Style.Cinematic", "Hotkey.Style.Cinematic"},
		{MotionPreset::Smooth, "AutoReframe.Style.Smooth", "Hotkey.Style.Smooth"},
		{MotionPreset::Responsive, "AutoReframe.Style.Responsive", "Hotkey.Style.Responsive"},
		{MotionPreset::Fast, "AutoReframe.Style.Fast", "Hotkey.Style.Fast"},
		{MotionPreset::Robotic, "AutoReframe.Style.Robotic", "Hotkey.Style.Robotic"},
	};
	for (int i = 0; i < 5; i++) {
		auto &hk = f->preset_hotkeys[i];
		hk.filter = f;
		hk.preset = kPresetKeys[i].preset;
		hk.id = obs_hotkey_register_source(source, kPresetKeys[i].name, T(kPresetKeys[i].text), hotkey_preset,
						   &hk);
	}

	obs_data_set_int(settings, S_TARGET, 0); /* track ids do not survive a restart */
	reframe_update(f, settings);
	return f;
}

static void reframe_destroy(void *data)
{
	auto *f = static_cast<reframe_filter *>(data);
	if (f->hk_toggle != OBS_INVALID_HOTKEY_ID)
		obs_hotkey_unregister(f->hk_toggle);
	if (f->hk_lock != OBS_INVALID_HOTKEY_ID)
		obs_hotkey_unregister(f->hk_lock);
	if (f->hk_unlock != OBS_INVALID_HOTKEY_ID)
		obs_hotkey_unregister(f->hk_unlock);
	for (auto &hk : f->preset_hotkeys)
		if (hk.id != OBS_INVALID_HOTKEY_ID)
			obs_hotkey_unregister(hk.id);

	f->worker.reset(); /* joins the inference thread */

	obs_enter_graphics();
	gs_effect_destroy(f->effect);
	gs_texrender_destroy(f->capture_tr);
	gs_stagesurface_destroy(f->stage);
	obs_leave_graphics();
	delete f;
}

static uint32_t reframe_width(void *data)
{
	auto *f = static_cast<reframe_filter *>(data);
	uint32_t sw, sh, ow, oh;
	source_size(f, sw, sh);
	output_size(f, sw, sh, ow, oh);
	return ow;
}

static uint32_t reframe_height(void *data)
{
	auto *f = static_cast<reframe_filter *>(data);
	uint32_t sw, sh, ow, oh;
	source_size(f, sw, sh);
	output_size(f, sw, sh, ow, oh);
	return oh;
}

static void reframe_tick(void *data, float seconds)
{
	auto *f = static_cast<reframe_filter *>(data);
	f->now += (double)seconds;

	uint32_t sw, sh;
	source_size(f, sw, sh);
	f->src_w = sw;
	f->src_h = sh;
	if (!sw || !sh)
		return;

	WorkerResult res;
	const bool fresh = f->worker->take_result(res);

	std::lock_guard<std::mutex> lock(f->mutex);
	if (fresh)
		f->tracker.update(res.detections, res.timestamp);

	const std::vector<Track> tracks = f->tracker.confirmed_tracks();

	if (f->unlock_requested) {
		f->framer.unlock();
		f->unlock_requested = false;
	}
	if (f->lock_requested) {
		const int id = f->framer.lock_subject(tracks, (float)sw, (float)sh);
		obs_log(LOG_INFO, "%s: %s", obs_source_get_name(f->source),
			id ? "subject locked" : "no subject to lock");
		f->lock_requested = false;
	}
	if (f->target_pending) {
		if (f->target_requested == 0)
			f->framer.unlock();
		else
			f->framer.lock_track(tracks, f->target_requested); /* ignored if no longer visible */
		f->target_pending = false;
		f->target_synced = -1; /* rewrite the setting to the real state */
	}

	/* On-screen numbers: keep them stable, reuse the smallest free one. */
	const int prev_locked = f->framer.locked_id();
	const auto prev_label = f->labels.find(prev_locked);
	const int locked_label = prev_label != f->labels.end() ? prev_label->second : 0;
	for (auto it = f->labels.begin(); it != f->labels.end();) {
		const bool alive =
			std::any_of(tracks.begin(), tracks.end(), [&](const Track &t) { return t.id == it->first; });
		it = alive ? std::next(it) : f->labels.erase(it);
	}
	for (const Track &t : tracks) {
		if (f->labels.count(t.id))
			continue;
		int n = 1;
		while (std::any_of(f->labels.begin(), f->labels.end(), [&](const auto &kv) { return kv.second == n; }))
			n++;
		f->labels[t.id] = n;
	}

	/* The camera always moves for the result, whatever view is shown. */
	uint32_t ow, oh;
	result_size(f, sw, sh, ow, oh);
	const float aspect = (float)ow / (float)oh;

	if (f->enabled)
		f->crop = f->framer.update(tracks, (float)sw, (float)sh, aspect, f->now, seconds);
	else if (f->crop.w <= 0.0f)
		f->crop = Framer::full_crop((float)sw, (float)sh, aspect);

	/* A re-acquired locked subject keeps its number. */
	const int locked = f->framer.locked_id();
	if (locked && locked != prev_locked && locked_label &&
	    std::none_of(f->labels.begin(), f->labels.end(),
			 [&](const auto &kv) { return kv.first != locked && kv.second == locked_label; }))
		f->labels[locked] = locked_label;

	f->visible.clear();
	for (const Track &t : tracks)
		f->visible.push_back({t.id, f->labels[t.id], t.det.box.cx()});
	std::sort(f->visible.begin(), f->visible.end(), [](const auto &a, const auto &b) { return a.label < b.label; });

	/* Keep the "Follow" setting in step with hotkeys and re-acquisition. */
	if (locked != f->target_synced) {
		obs_data_t *settings = obs_source_get_settings(f->source);
		obs_data_set_int(settings, S_TARGET, locked);
		obs_data_release(settings);
		f->target_synced = locked;
	}

	f->overlay.clear();
	if (view_mode(f) != DEBUG_OFF) {
		const std::vector<int> &active = f->framer.active_ids();
		for (const Track &t : tracks) {
			OverlayBox b;
			b.box = t.det.box;
			b.label = f->labels[t.id];
			b.active = std::find(active.begin(), active.end(), t.id) != active.end();
			b.locked = t.id == f->framer.locked_id();
			f->overlay.push_back(b);
		}
	}
}

/* Copy a downscaled frame to the CPU for detection, one frame late to avoid GPU stalls. */
static void capture_for_detection(reframe_filter *f, obs_source_t *target, uint32_t sw, uint32_t sh)
{
	if (f->staged) {
		uint8_t *data = nullptr;
		uint32_t linesize = 0;
		if (gs_stagesurface_map(f->stage, &data, &linesize)) {
			std::vector<uint8_t> buf((size_t)linesize * f->stage_h);
			std::memcpy(buf.data(), data, buf.size());
			gs_stagesurface_unmap(f->stage);
			f->worker->submit(std::move(buf), (int)f->stage_w, (int)f->stage_h, (int)linesize,
					  f->staged_time);
		}
		f->staged = false;
		return;
	}

	if (!f->enabled || f->now - f->last_capture < 1.0 / (double)f->detect_fps || !f->worker->idle())
		return;

	const float scale = std::min(1.0f, (float)kCaptureMaxSide / (float)std::max(sw, sh));
	const uint32_t cw = std::max<uint32_t>(16, (uint32_t)std::lround((float)sw * scale));
	const uint32_t ch = std::max<uint32_t>(16, (uint32_t)std::lround((float)sh * scale));

	if (!f->capture_tr)
		f->capture_tr = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
	if (!f->stage || f->stage_w != cw || f->stage_h != ch) {
		gs_stagesurface_destroy(f->stage);
		f->stage = gs_stagesurface_create(cw, ch, GS_BGRA);
		f->stage_w = cw;
		f->stage_h = ch;
	}
	if (!f->stage)
		return;

	gs_texrender_reset(f->capture_tr);
	if (!gs_texrender_begin(f->capture_tr, cw, ch))
		return;
	struct vec4 clear_color;
	vec4_zero(&clear_color);
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, (float)sw, 0.0f, (float)sh, -100.0f, 100.0f);
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
	/*
	 * Same rule as obs_source_process_filter_begin(): a synchronous source
	 * without custom draw renders through the current effect, so give it
	 * the default one.
	 */
	const uint32_t flags = obs_source_get_output_flags(target);
	const bool custom_draw = (flags & OBS_SOURCE_CUSTOM_DRAW) != 0;
	const bool async = (flags & OBS_SOURCE_ASYNC) != 0;
	if (target == obs_filter_get_parent(f->source) && !custom_draw && !async) {
		gs_effect_t *def = obs_get_base_effect(OBS_EFFECT_DEFAULT);
		while (gs_effect_loop(def, "Draw"))
			obs_source_video_render(target);
	} else {
		obs_source_video_render(target);
	}
	gs_blend_state_pop();
	gs_texrender_end(f->capture_tr);

	gs_stage_texture(f->stage, gs_texrender_get_texture(f->capture_tr));
	f->staged = true;
	f->staged_time = f->now;
	f->last_capture = f->now;
}

static void draw_rect_outline(gs_eparam_t *color_param, const struct vec4 *color, float x, float y, float w, float h,
			      float t)
{
	gs_effect_set_vec4(color_param, color);
	const float rects[4][4] = {
		{x, y, w, t},
		{x, y + h - t, w, t},
		{x, y, t, h},
		{x + w - t, y, t, h},
	};
	for (const auto &r : rects) {
		if (r[2] <= 0.0f || r[3] <= 0.0f)
			continue;
		gs_matrix_push();
		gs_matrix_translate3f(r[0], r[1], 0.0f);
		gs_draw_sprite(nullptr, 0, (uint32_t)std::max(1.0f, r[2]), (uint32_t)std::max(1.0f, r[3]));
		gs_matrix_pop();
	}
}

static void fill_rect(float x, float y, float w, float h)
{
	if (w < 1.0f || h < 1.0f)
		return;
	gs_matrix_push();
	gs_matrix_translate3f(x, y, 0.0f);
	gs_draw_sprite(nullptr, 0, (uint32_t)w, (uint32_t)h);
	gs_matrix_pop();
}

/* Draws a number with seven-segment glyphs (libobs has no text rendering). */
static void draw_number(float x, float y, float h, int number)
{
	static const uint8_t kSegments[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
	const std::string digits = std::to_string(number);
	const float w = std::round(h * 0.55f);
	const float t = std::max(2.0f, std::round(h / 7.0f));
	const float half = std::round(h / 2.0f);
	for (char ch : digits) {
		const uint8_t m = kSegments[ch - '0'];
		if (m & 0x01)
			fill_rect(x, y, w, t); /* a: top */
		if (m & 0x02)
			fill_rect(x + w - t, y, t, half); /* b: top right */
		if (m & 0x04)
			fill_rect(x + w - t, y + half, t, h - half); /* c: bottom right */
		if (m & 0x08)
			fill_rect(x, y + h - t, w, t); /* d: bottom */
		if (m & 0x10)
			fill_rect(x, y + half, t, h - half); /* e: bottom left */
		if (m & 0x20)
			fill_rect(x, y, t, half); /* f: top left */
		if (m & 0x40)
			fill_rect(x, y + half - t / 2.0f, w, t); /* g: middle */
		x += w + t * 1.5f;
	}
}

static void draw_overlay(reframe_filter *f, const Rect &view, uint32_t out_w, uint32_t out_h, bool show_crop)
{
	std::vector<OverlayBox> boxes;
	Rect crop;
	{
		std::lock_guard<std::mutex> lock(f->mutex);
		boxes = f->overlay;
		crop = f->crop;
	}
	if (view.w <= 0.0f || view.h <= 0.0f)
		return;

	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *color = gs_effect_get_param_by_name(solid, "color");
	const float sx = (float)out_w / view.w;
	const float sy = (float)out_h / view.h;
	const float thickness = std::max(2.0f, (float)out_h / 270.0f);

	struct vec4 green, yellow, red, cyan, shade, black;
	vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
	vec4_set(&shade, 0.0f, 0.0f, 0.0f, 0.55f);
	vec4_set(&green, 0.2f, 1.0f, 0.3f, 1.0f);
	vec4_set(&yellow, 1.0f, 0.85f, 0.1f, 1.0f);
	vec4_set(&red, 1.0f, 0.25f, 0.25f, 1.0f);
	vec4_set(&cyan, 0.2f, 0.8f, 1.0f, 1.0f);

	gs_blend_state_push();
	gs_reset_blend_state();
	while (gs_effect_loop(solid, "Solid")) {
		if (show_crop) {
			/* Darken what falls outside the result (edges snapped to whole pixels: no seams). */
			const float cx0 = std::round((crop.x - view.x) * sx), cy0 = std::round((crop.y - view.y) * sy);
			const float cx1 = std::round((crop.x + crop.w - view.x) * sx);
			const float cy1 = std::round((crop.y + crop.h - view.y) * sy);
			const float W = (float)out_w, H = (float)out_h;
			gs_effect_set_vec4(color, &shade);
			const float shades[4][4] = {
				{0.0f, 0.0f, W, cy0},
				{0.0f, cy1, W, H - cy1},
				{0.0f, cy0, cx0, cy1 - cy0},
				{cx1, cy0, W - cx1, cy1 - cy0},
			};
			for (const auto &r : shades) {
				if (r[2] < 1.0f || r[3] < 1.0f)
					continue;
				gs_matrix_push();
				gs_matrix_translate3f(r[0], r[1], 0.0f);
				gs_draw_sprite(nullptr, 0, (uint32_t)r[2], (uint32_t)r[3]);
				gs_matrix_pop();
			}
		}
		for (const OverlayBox &b : boxes) {
			const float x = (b.box.x * (float)f->src_w - view.x) * sx;
			const float y = (b.box.y * (float)f->src_h - view.y) * sy;
			const float w = b.box.w * (float)f->src_w * sx;
			const float h = b.box.h * (float)f->src_h * sy;
			const struct vec4 *c = b.locked ? &red : (b.active ? &green : &yellow);
			draw_rect_outline(color, c, x, y, w, h, thickness);

			/* Number badge above the box (inside it if there is no room). */
			const float dh = std::max(12.0f, std::round((float)out_h / 30.0f));
			const float pad = std::round(dh * 0.3f);
			const int ndig = (int)std::to_string(b.label).size();
			const float bw = ndig * std::round(dh * 0.55f) +
					 (ndig - 1) * std::max(2.0f, std::round(dh / 7.0f)) * 1.5f + 2.0f * pad;
			const float bh = dh + 2.0f * pad;
			const float bx = std::round(x);
			const float by = std::round(y - bh >= 0.0f ? y - bh : y);
			gs_effect_set_vec4(color, c);
			fill_rect(bx, by, bw, bh);
			gs_effect_set_vec4(color, &black);
			draw_number(bx + pad, by + pad, dh, b.label);
		}
		if (show_crop)
			draw_rect_outline(color, &cyan, (crop.x - view.x) * sx, (crop.y - view.y) * sy, crop.w * sx,
					  crop.h * sy, thickness * 1.5f);
	}
	gs_blend_state_pop();
}

static void reframe_render(void *data, gs_effect_t *)
{
	auto *f = static_cast<reframe_filter *>(data);
	obs_source_t *target = obs_filter_get_target(f->source);
	obs_source_t *parent = obs_filter_get_parent(f->source);
	const uint32_t sw = f->src_w, sh = f->src_h;

	if (!target || !parent || !sw || !sh || !f->effect) {
		obs_source_skip_video_filter(f->source);
		return;
	}

	capture_for_detection(f, target, sw, sh);

	const int mode = view_mode(f);
	uint32_t ow, oh;
	output_size(f, sw, sh, ow, oh);

	Rect view;
	if (mode == DEBUG_FULL_FRAME) {
		view = Rect{0.0f, 0.0f, (float)sw, (float)sh};
	} else {
		std::lock_guard<std::mutex> lock(f->mutex);
		view = f->crop;
	}
	if (view.w <= 0.0f || view.h <= 0.0f)
		view = Framer::full_crop((float)sw, (float)sh, (float)ow / (float)oh);

	if (!obs_source_process_filter_begin(f->source, GS_RGBA, OBS_NO_DIRECT_RENDERING))
		return;

	struct vec2 mul, add;
	vec2_set(&mul, view.w / (float)sw, view.h / (float)sh);
	vec2_set(&add, view.x / (float)sw, view.y / (float)sh);
	gs_effect_set_vec2(f->param_mul, &mul);
	gs_effect_set_vec2(f->param_add, &add);

	obs_source_process_filter_end(f->source, f->effect, ow, oh);

	if (mode != DEBUG_OFF)
		draw_overlay(f, view, ow, oh, mode == DEBUG_FULL_FRAME);
}

static struct obs_source_info make_reframe_filter_info()
{
	struct obs_source_info info = {};
	info.id = "autoreframe_filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = reframe_get_name;
	info.create = reframe_create;
	info.destroy = reframe_destroy;
	info.update = reframe_update;
	info.get_defaults = reframe_defaults;
	info.get_properties = reframe_properties;
	info.get_width = reframe_width;
	info.get_height = reframe_height;
	info.video_tick = reframe_tick;
	info.video_render = reframe_render;
	return info;
}

extern "C" void register_reframe_filter(void)
{
	static struct obs_source_info info = make_reframe_filter_info();
	obs_register_source(&info);
}
