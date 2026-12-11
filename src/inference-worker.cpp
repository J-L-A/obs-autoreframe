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

#include "inference-worker.hpp"

#include <obs-module.h>
#include <plugin-support.h>

#include <chrono>
#include <cstdio>

namespace autoreframe {

static const char *kFaceModel = "face_yunet_2023mar.onnx";
static const char *kPersonModel = "person_yolox_nano.onnx";

InferenceWorker::InferenceWorker()
{
	thread_ = std::thread([this] { run(); });
}

InferenceWorker::~InferenceWorker()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		stop_ = true;
	}
	cv_.notify_all();
	if (thread_.joinable())
		thread_.join();
}

void InferenceWorker::configure(const WorkerConfig &cfg)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		config_ = cfg;
		config_dirty_ = true;
	}
	cv_.notify_all();
}

bool InferenceWorker::idle() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return !has_frame_ && !busy_;
}

void InferenceWorker::submit(std::vector<uint8_t> &&bgra, int width, int height, int stride, double timestamp)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		frame_ = std::move(bgra);
		frame_w_ = width;
		frame_h_ = height;
		frame_stride_ = stride;
		frame_time_ = timestamp;
		has_frame_ = true;
	}
	cv_.notify_all();
}

bool InferenceWorker::take_result(WorkerResult &out)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (!has_result_)
		return false;
	out = std::move(result_);
	has_result_ = false;
	return true;
}

std::string InferenceWorker::status() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return status_;
}

void InferenceWorker::reload_models(const WorkerConfig &cfg)
{
	std::string err;
	if (!ort_initialize(cfg.library_dir, err)) {
		obs_log(LOG_ERROR, "ONNX Runtime unavailable: %s", err.c_str());
		std::lock_guard<std::mutex> lock(mutex_);
		status_ = "Error: ONNX Runtime unavailable (" + err + ")";
		return;
	}

	const bool need_face = cfg.mode != DetectMode::People;
	const bool need_person = cfg.mode != DetectMode::Faces;
	std::string summary;
	std::string problems;

	auto load = [&](std::unique_ptr<Detector> &slot, bool needed, ModelKind kind, const char *file,
			const char *label) {
		if (!needed) {
			slot.reset();
			return;
		}
		slot = std::make_unique<Detector>();
		std::string e;
		const std::string path = cfg.models_dir + "/" + file;
		if (!slot->load(kind, path, cfg.device, cfg.threads, e)) {
			obs_log(LOG_ERROR, "failed to load %s model '%s': %s", label, path.c_str(), e.c_str());
			problems += std::string(problems.empty() ? "" : "; ") + label + ": " + e;
			slot.reset();
			return;
		}
		if (!e.empty())
			obs_log(LOG_WARNING, "%s model: %s", label, e.c_str());
		obs_log(LOG_INFO, "%s model loaded (%s)", label, slot->provider().c_str());
		summary += std::string(summary.empty() ? "" : ", ") + label + " (" + slot->provider() + ")";
	};

	load(face_, need_face, ModelKind::YuNetFace, kFaceModel, "face");
	load(person_, need_person, ModelKind::YoloxPerson, kPersonModel, "person");

	std::lock_guard<std::mutex> lock(mutex_);
	status_ = problems.empty() ? "Ready: " + summary : "Error: " + problems;
}

void InferenceWorker::run()
{
	std::vector<uint8_t> frame;
	for (;;) {
		WorkerConfig cfg;
		bool reload = false;
		int w = 0, h = 0, stride = 0;
		double ts = 0.0;
		{
			std::unique_lock<std::mutex> lock(mutex_);
			cv_.wait(lock, [this] { return stop_ || config_dirty_ || has_frame_; });
			if (stop_)
				break;
			if (config_dirty_) {
				cfg = config_;
				config_dirty_ = false;
				reload = !active_.same_models(cfg) || (!face_ && !person_);
				busy_ = true;
			} else {
				cfg = active_;
			}
			if (!reload && has_frame_) {
				frame.swap(frame_);
				w = frame_w_;
				h = frame_h_;
				stride = frame_stride_;
				ts = frame_time_;
				has_frame_ = false;
				busy_ = true;
			}
		}

		if (reload) {
			reload_models(cfg);
			active_ = cfg;
			std::lock_guard<std::mutex> lock(mutex_);
			busy_ = false;
			continue;
		}
		active_ = cfg; /* thresholds may have changed */

		if (w <= 0 || h <= 0) {
			std::lock_guard<std::mutex> lock(mutex_);
			busy_ = false;
			continue;
		}

		WorkerResult res;
		res.timestamp = ts;
		const auto t0 = std::chrono::steady_clock::now();
		try {
			if (face_)
				res.detections = face_->detect(frame.data(), w, h, stride, cfg.face_threshold);
			const bool run_person = person_ && (cfg.mode == DetectMode::People || res.detections.empty());
			if (run_person) {
				std::vector<Detection> people =
					person_->detect(frame.data(), w, h, stride, cfg.person_threshold);
				res.detections.insert(res.detections.end(), people.begin(), people.end());
			}
		} catch (const std::exception &e) {
			obs_log(LOG_WARNING, "inference failed: %s", e.what());
		}
		res.inference_ms =
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

		std::lock_guard<std::mutex> lock(mutex_);
		result_ = std::move(res);
		has_result_ = true;
		busy_ = false;
	}
}

} // namespace autoreframe
