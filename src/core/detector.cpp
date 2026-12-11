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

/* The API table is initialized explicitly once the runtime is loaded. */
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef AUTOREFRAME_HAVE_DML
#include <dml_provider_factory.h>
#endif
#endif

#include "decoders.hpp"
#include "detector.hpp"
#include "preprocess.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace autoreframe {

namespace {

std::mutex g_ort_mutex;
bool g_ort_ready = false;
std::weak_ptr<Ort::Env> g_env;

std::shared_ptr<Ort::Env> acquire_env()
{
	std::lock_guard<std::mutex> lock(g_ort_mutex);
	std::shared_ptr<Ort::Env> env = g_env.lock();
	if (!env) {
		env = std::make_shared<Ort::Env>(ORT_LOGGING_LEVEL_WARNING, "obs-autoreframe");
		g_env = env;
	}
	return env;
}

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string &s)
{
	if (s.empty())
		return std::wstring();
	const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
	std::wstring out((size_t)n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), n);
	return out;
}
#endif

} // namespace

bool ort_initialize(const std::string &library_dir, std::string &error)
{
	std::lock_guard<std::mutex> lock(g_ort_mutex);
	if (g_ort_ready)
		return true;

#ifdef _WIN32
	/*
	 * The plugin does not link against onnxruntime.dll. Load the bundled
	 * copy by full path so the old one Windows ships in System32 is never
	 * used. Its dependencies (DirectML.dll) are resolved from the same
	 * folder thanks to LOAD_WITH_ALTERED_SEARCH_PATH.
	 */
	std::wstring dir = utf8_to_wide(library_dir);
	if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/')
		dir += L'\\';
	const std::wstring dll = dir + L"onnxruntime.dll";
	HMODULE mod = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!mod) {
		error = "could not load onnxruntime.dll from '" + library_dir + "' (error " +
			std::to_string(GetLastError()) + ")";
		return false;
	}
	using GetApiBaseFn = const OrtApiBase *(ORT_API_CALL *)(void);
	auto get_api_base = reinterpret_cast<GetApiBaseFn>(GetProcAddress(mod, "OrtGetApiBase"));
	if (!get_api_base) {
		error = "onnxruntime.dll does not export OrtGetApiBase";
		return false;
	}
	const OrtApi *api = get_api_base()->GetApi(ORT_API_VERSION);
#else
	(void)library_dir;
	const OrtApi *api = OrtGetApiBase()->GetApi(ORT_API_VERSION);
#endif
	if (!api) {
		error = "the ONNX Runtime library is older than the version this plugin was built with (API " +
			std::to_string(ORT_API_VERSION) + ")";
		return false;
	}
	Ort::InitApi(api);
	g_ort_ready = true;
	return true;
}

struct Detector::Impl {
	ModelKind kind = ModelKind::YuNetFace;
	std::shared_ptr<Ort::Env> env;
	std::unique_ptr<Ort::Session> session;
	std::string provider = "none";
	int in_w = 0;
	int in_h = 0;
	std::string input_name;
	std::vector<std::string> output_names;
	std::vector<const char *> output_name_ptrs;
	std::vector<float> input;
};

Detector::Detector() : impl_(std::make_unique<Impl>()) {}

Detector::~Detector()
{
	impl_->session.reset();
	impl_->env.reset();
}

bool Detector::loaded() const
{
	return impl_->session != nullptr;
}

ModelKind Detector::kind() const
{
	return impl_->kind;
}

std::string Detector::provider() const
{
	return impl_->provider;
}

static std::unique_ptr<Ort::Session> create_session(Ort::Env &env, const std::string &path, Device device, int threads,
						    std::string &provider)
{
	Ort::SessionOptions so;
	so.SetIntraOpNumThreads(std::max(1, threads));
	so.SetInterOpNumThreads(1);
	so.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
	provider = "CPU";

	if (device == Device::GPU) {
#if defined(__APPLE__)
		so.AppendExecutionProvider("CoreML", {{"ModelFormat", "MLProgram"}, {"MLComputeUnits", "ALL"}});
		provider = "CoreML";
#elif defined(_WIN32) && defined(AUTOREFRAME_HAVE_DML)
		const OrtDmlApi *dml = nullptr;
		Ort::ThrowOnError(Ort::GetApi().GetExecutionProviderApi("DML", ORT_API_VERSION,
									reinterpret_cast<const void **>(&dml)));
		if (dml) {
			so.DisableMemPattern();
			so.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
			Ort::ThrowOnError(dml->SessionOptionsAppendExecutionProvider_DML(so, 0));
			provider = "DirectML";
		}
#endif
	}

#ifdef _WIN32
	const std::wstring wpath = utf8_to_wide(path);
	return std::make_unique<Ort::Session>(env, wpath.c_str(), so);
#else
	return std::make_unique<Ort::Session>(env, path.c_str(), so);
#endif
}

bool Detector::load(ModelKind kind, const std::string &model_path_utf8, Device device, int threads, std::string &error)
{
	impl_->session.reset();
	impl_->kind = kind;
	impl_->provider = "none";

	try {
		if (!impl_->env)
			impl_->env = acquire_env();

		try {
			impl_->session = create_session(*impl_->env, model_path_utf8, device, threads, impl_->provider);
		} catch (const Ort::Exception &e) {
			if (device != Device::GPU)
				throw;
			/* GPU provider unavailable: fall back to the CPU. */
			error = std::string("GPU provider failed, using CPU: ") + e.what();
			impl_->session =
				create_session(*impl_->env, model_path_utf8, Device::CPU, threads, impl_->provider);
		}

		Ort::AllocatorWithDefaultOptions alloc;
		impl_->input_name = impl_->session->GetInputNameAllocated(0, alloc).get();
		const std::vector<int64_t> shape =
			impl_->session->GetInputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape();
		const int default_size = kind == ModelKind::YuNetFace ? 640 : 416;
		impl_->in_h = shape.size() == 4 && shape[2] > 0 ? (int)shape[2] : default_size;
		impl_->in_w = shape.size() == 4 && shape[3] > 0 ? (int)shape[3] : default_size;

		impl_->output_names.clear();
		const size_t n_out = impl_->session->GetOutputCount();
		for (size_t i = 0; i < n_out; i++)
			impl_->output_names.push_back(impl_->session->GetOutputNameAllocated(i, alloc).get());
		impl_->output_name_ptrs.clear();
		for (const std::string &n : impl_->output_names)
			impl_->output_name_ptrs.push_back(n.c_str());

		impl_->input.assign((size_t)3 * (size_t)impl_->in_w * (size_t)impl_->in_h, 0.0f);
	} catch (const std::exception &e) {
		impl_->session.reset();
		error = e.what();
		return false;
	}
	return true;
}

std::vector<Detection> Detector::detect(const uint8_t *bgra, int width, int height, int stride, float score_threshold)
{
	std::vector<Detection> result;
	if (!impl_->session || !bgra || width <= 0 || height <= 0)
		return result;

	const bool yunet = impl_->kind == ModelKind::YuNetFace;
	const LetterboxInfo lb = letterbox_bgra_to_bgr_planar(bgra, width, height, stride, impl_->in_w, impl_->in_h,
							      yunet ? 0.0f : 114.0f, impl_->input.data());

	const std::array<int64_t, 4> shape{1, 3, impl_->in_h, impl_->in_w};
	Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
	Ort::Value tensor = Ort::Value::CreateTensor<float>(mem, impl_->input.data(), impl_->input.size(), shape.data(),
							    shape.size());
	const char *input_names[] = {impl_->input_name.c_str()};

	std::vector<Ort::Value> outputs = impl_->session->Run(Ort::RunOptions{nullptr}, input_names, &tensor, 1,
							      impl_->output_name_ptrs.data(),
							      impl_->output_name_ptrs.size());

	std::vector<Detection> raw;
	if (yunet) {
		YuNetOutputs yo;
		static const char *strides[3] = {"8", "16", "32"};
		for (size_t i = 0; i < impl_->output_names.size(); i++) {
			const std::string &name = impl_->output_names[i];
			const float *data = outputs[i].GetTensorData<float>();
			for (int s = 0; s < 3; s++) {
				const std::string suffix = std::string("_") + strides[s];
				if (name == "cls" + suffix)
					yo.cls[s] = data;
				else if (name == "obj" + suffix)
					yo.obj[s] = data;
				else if (name == "bbox" + suffix)
					yo.bbox[s] = data;
			}
		}
		raw = decode_yunet(yo, impl_->in_w, impl_->in_h, lb.scale, score_threshold);
		raw = nms(std::move(raw), 0.3f);
	} else {
		const std::vector<int64_t> oshape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
		if (oshape.size() != 3)
			return result;
		raw = decode_yolox(outputs[0].GetTensorData<float>(), (int)oshape[1], (int)oshape[2], impl_->in_w,
				   impl_->in_h, lb.scale, score_threshold, 0);
		raw = nms(std::move(raw), 0.45f);
	}

	const float inv_w = 1.0f / (float)width;
	const float inv_h = 1.0f / (float)height;
	for (Detection d : raw) {
		float x0 = std::clamp(d.box.x * inv_w, 0.0f, 1.0f);
		float y0 = std::clamp(d.box.y * inv_h, 0.0f, 1.0f);
		float x1 = std::clamp(d.box.right() * inv_w, 0.0f, 1.0f);
		float y1 = std::clamp(d.box.bottom() * inv_h, 0.0f, 1.0f);
		if (x1 - x0 <= 0.0f || y1 - y0 <= 0.0f)
			continue;
		d.box = Rect{x0, y0, x1 - x0, y1 - y0};
		result.push_back(d);
	}
	return result;
}

} // namespace autoreframe
