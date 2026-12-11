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

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace autoreframe {

enum class ModelKind { YuNetFace, YoloxPerson };
enum class Device { Auto = 0, CPU = 1, GPU = 2 };

/*
 * Make ONNX Runtime usable. On Windows the bundled onnxruntime.dll is
 * loaded at runtime from `library_dir` so that an older copy in System32 is
 * never picked up. Safe to call repeatedly. Returns false with a message
 * when the runtime could not be loaded.
 */
bool ort_initialize(const std::string &library_dir, std::string &error);

/* One ONNX model plus the matching pre/post-processing. Not thread-safe. */
class Detector {
public:
	Detector();
	~Detector();
	Detector(const Detector &) = delete;
	Detector &operator=(const Detector &) = delete;

	bool load(ModelKind kind, const std::string &model_path_utf8, Device device, int threads, std::string &error);
	bool loaded() const;
	ModelKind kind() const;
	/* Human-readable execution provider actually in use (e.g. "CoreML", "CPU"). */
	std::string provider() const;

	/*
	 * Run detection on a BGRA8 image. Returned boxes are normalized to the
	 * image (0..1) and already filtered with NMS.
	 */
	std::vector<Detection> detect(const uint8_t *bgra, int width, int height, int stride, float score_threshold);

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace autoreframe
