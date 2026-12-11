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

#include "core/detector.hpp"
#include "core/types.hpp"

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace autoreframe {

enum class DetectMode { Faces = 0, People = 1, FacesThenPeople = 2 };

struct WorkerConfig {
	DetectMode mode = DetectMode::Faces;
	Device device = Device::Auto;
	int threads = 2;
	float face_threshold = 0.6f;
	float person_threshold = 0.45f;
	std::string models_dir;  /* folder holding the .onnx files */
	std::string library_dir; /* folder holding the ONNX Runtime library (Windows) */

	bool same_models(const WorkerConfig &o) const
	{
		return mode == o.mode && device == o.device && threads == o.threads && models_dir == o.models_dir;
	}
};

struct WorkerResult {
	std::vector<Detection> detections;
	double timestamp = 0.0; /* filter clock time of the analysed frame */
	double inference_ms = 0.0;
};

/*
 * Runs detection on a background thread so the OBS graphics thread never
 * waits for inference. Holds at most one pending frame.
 */
class InferenceWorker {
public:
	InferenceWorker();
	~InferenceWorker();

	void configure(const WorkerConfig &cfg);

	/* True when no frame is queued or being processed. */
	bool idle() const;

	/* Queue a BGRA frame (ownership of the buffer is taken). */
	void submit(std::vector<uint8_t> &&bgra, int width, int height, int stride, double timestamp);

	/* Fetch the newest result if there is one not yet taken. */
	bool take_result(WorkerResult &out);

	/* Short status line for the properties dialog. */
	std::string status() const;

private:
	void run();
	void reload_models(const WorkerConfig &cfg);

	mutable std::mutex mutex_;
	std::condition_variable cv_;
	std::thread thread_;
	bool stop_ = false;

	WorkerConfig config_;
	bool config_dirty_ = false;

	bool has_frame_ = false;
	bool busy_ = false;
	std::vector<uint8_t> frame_;
	int frame_w_ = 0, frame_h_ = 0, frame_stride_ = 0;
	double frame_time_ = 0.0;

	bool has_result_ = false;
	WorkerResult result_;
	std::string status_ = "Starting…";

	/* Only touched by the worker thread. */
	WorkerConfig active_;
	std::unique_ptr<Detector> face_;
	std::unique_ptr<Detector> person_;
};

} // namespace autoreframe
