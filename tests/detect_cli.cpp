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

/*
 * Runs the bundled models on a binary PPM (P6) image and prints the
 * detections in pixels:  detect_cli [--gpu] image.ppm
 * With --smoke it only checks that both models load and run.
 */

#include "detector.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace autoreframe;

static bool read_ppm(const char *path, int &w, int &h, std::vector<uint8_t> &bgra)
{
	std::ifstream f(path, std::ios::binary);
	std::string magic;
	int maxval = 0;
	f >> magic >> w >> h >> maxval;
	f.get();
	if (!f || magic != "P6" || maxval != 255 || w <= 0 || h <= 0)
		return false;
	std::vector<uint8_t> rgb((size_t)w * (size_t)h * 3);
	f.read(reinterpret_cast<char *>(rgb.data()), (std::streamsize)rgb.size());
	if (!f)
		return false;
	bgra.resize((size_t)w * (size_t)h * 4);
	for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
		bgra[i * 4 + 0] = rgb[i * 3 + 2];
		bgra[i * 4 + 1] = rgb[i * 3 + 1];
		bgra[i * 4 + 2] = rgb[i * 3 + 0];
		bgra[i * 4 + 3] = 255;
	}
	return true;
}

int main(int argc, char **argv)
{
	bool smoke = false;
	Device device = Device::CPU;
	const char *image = nullptr;
	for (int i = 1; i < argc; i++) {
		if (!std::strcmp(argv[i], "--smoke"))
			smoke = true;
		else if (!std::strcmp(argv[i], "--gpu"))
			device = Device::GPU;
		else
			image = argv[i];
	}

	int w = 640, h = 360;
	std::vector<uint8_t> bgra;
	if (smoke) {
		bgra.assign((size_t)w * (size_t)h * 4, 128);
	} else if (!image || !read_ppm(image, w, h, bgra)) {
		std::fprintf(stderr, "usage: detect_cli [--gpu] image.ppm | --smoke\n");
		return 2;
	}

	std::string err;
	std::string exe_dir = argv[0];
	const size_t slash = exe_dir.find_last_of("/\\");
	exe_dir = slash == std::string::npos ? "." : exe_dir.substr(0, slash);
	if (!ort_initialize(exe_dir, err)) {
		std::fprintf(stderr, "ONNX Runtime: %s\n", err.c_str());
		return 1;
	}

	const std::string models = AUTOREFRAME_MODELS_DIR;
	const struct {
		ModelKind kind;
		const char *file;
		const char *label;
	} runs[] = {
		{ModelKind::YuNetFace, "/face_yunet_2023mar.onnx", "face"},
		{ModelKind::YoloxPerson, "/person_yolox_nano.onnx", "person"},
	};

	for (const auto &run : runs) {
		Detector det;
		err.clear();
		if (!det.load(run.kind, models + run.file, device, 2, err)) {
			std::fprintf(stderr, "load %s failed: %s\n", run.file, err.c_str());
			return 1;
		}
		if (!err.empty())
			std::fprintf(stderr, "note: %s\n", err.c_str());

		std::vector<Detection> dets;
		const int iterations = smoke ? 1 : 10;
		const auto t0 = std::chrono::steady_clock::now();
		for (int i = 0; i < iterations; i++)
			dets = det.detect(bgra.data(), w, h, w * 4, run.kind == ModelKind::YuNetFace ? 0.6f : 0.4f);
		const auto t1 = std::chrono::steady_clock::now();
		const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count() / iterations;

		std::printf("%s [%s] %.1f ms: %zu detections\n", run.label, det.provider().c_str(), ms, dets.size());
		for (const Detection &d : dets)
			std::printf("  %.1f %.1f %.1f %.1f  score %.2f\n", d.box.x * (float)w, d.box.y * (float)h,
				    d.box.w * (float)w, d.box.h * (float)h, d.score);
	}
	return 0;
}
