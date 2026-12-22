#include "drum_ai.h"

#include "platform.h"
#ifndef _WIN32
#include <dlfcn.h>
#endif
#ifdef _WIN32
#include <dxgi1_6.h>
#include <wrl/client.h>
#endif

#include <algorithm>
#include <array>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <vector>

#include "launcher_log.h"
#include "onnxruntime_c_api.h"
#include "onnxruntime_float16.h"

namespace launcher {
namespace {

#ifdef _WIN32
using Microsoft::WRL::ComPtr;
constexpr const char* kRuntimeFile = "onnxruntime.dll";
#else
// macOS: the CPU only (no DirectML), by libonnxruntime.dylib beside the launcher where it is.
using HMODULE = void*;
constexpr const char* kRuntimeFile = "libonnxruntime.dylib";
void* GetProcAddress(HMODULE library, const char* name) { return dlsym(library, name); }
void FreeLibrary(HMODULE library) { dlclose(library); }
#endif
constexpr std::array<int64_t, 4> kShape{2, 1, DrumAi::kFrames, DrumAi::kBins};

struct Half : onnxruntime_float16::Float16Impl<Half> {
  static uint16_t Encode(float value) { return ToUint16Impl(value); }
  static float Decode(uint16_t bits) {
    Half value;
    value.val = bits;
    return value.ToFloatImpl();
  }
};

#ifndef _WIN32
std::filesystem::path ModuleFolder() {
  // The model is no code: in an .app, a resource.
  return platform::ExecutableFolder();
}

std::filesystem::path ModelPath(const std::filesystem::path& folder) {
  const std::filesystem::path bundle = platform::AppBundle();
  return (bundle.empty() ? folder : bundle / "Contents" / "Resources") / "drums.fp16.onnx";
}

HMODULE LoadLocal(const std::filesystem::path& path, const char* name) {
  HMODULE library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    const char* why = dlerror();
    throw std::runtime_error(std::string(name) + " could not be loaded (" + (why ? why : "?") + ")");
  }
  return library;
}

int DirectMlAdapter(std::wstring* name = nullptr) {
  if (name) *name = platform::Wide(platform::GraphicsName());
  throw std::runtime_error("DirectML is Windows'");
}
#else
std::filesystem::path ModelPath(const std::filesystem::path& folder) { return folder / L"drums.fp16.onnx"; }

std::filesystem::path ModuleFolder() {
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&ModuleFolder), &module)) {
    throw std::runtime_error("could not locate the launcher");
  }
  std::wstring path(32768, L'\0');
  const DWORD size = GetModuleFileNameW(module, path.data(), DWORD(path.size()));
  if (!size || size >= path.size()) throw std::runtime_error("could not locate the launcher");
  path.resize(size);
  return std::filesystem::path(path).parent_path();
}

HMODULE LoadLocal(const std::filesystem::path& path, const char* name) {
  HMODULE library = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!library) {
    throw std::runtime_error(std::string(name) + " could not be loaded (Windows error " +
                             std::to_string(GetLastError()) + ")");
  }
  return library;
}

// ORT's device id follows EnumAdapters. Use the LUID to find that index for DXGI's preferred hardware adapter.
int DirectMlAdapter(std::wstring* name = nullptr) {
  ComPtr<IDXGIFactory6> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
    throw std::runtime_error("DXGI could not enumerate high-performance adapters");
  }
  ComPtr<IDXGIAdapter1> preferred;
  for (UINT i = 0; factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                       IID_PPV_ARGS(&preferred)) == S_OK; ++i) {
    DXGI_ADAPTER_DESC1 want{};
    if (FAILED(preferred->GetDesc1(&want)) || (want.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
      preferred.Reset();
      continue;
    }
    ComPtr<IDXGIAdapter> adapter;
    for (UINT j = 0; factory->EnumAdapters(j, &adapter) == S_OK; ++j) {
      DXGI_ADAPTER_DESC desc{};
      if (SUCCEEDED(adapter->GetDesc(&desc)) && desc.AdapterLuid.LowPart == want.AdapterLuid.LowPart &&
          desc.AdapterLuid.HighPart == want.AdapterLuid.HighPart) {
        if (name) *name = desc.Description;
        return int(j);
      }
      adapter.Reset();
    }
    preferred.Reset();
  }
  throw std::runtime_error("DXGI found no hardware adapter for DirectML");
}
#endif

}  // namespace

struct DrumAi::Runtime {
  explicit Runtime(bool directml, int threads) : want_directml(directml), cpu_threads(threads) {}

  ~Runtime() {
    ResetSession();
    if (memory) api->ReleaseMemoryInfo(memory);
    if (env) api->ReleaseEnv(env);
    if (ort) FreeLibrary(ort);
    if (dml) FreeLibrary(dml);
  }

  void Check(OrtStatus* status) const {
    if (!status) return;
    const std::unique_ptr<OrtStatus, decltype(api->ReleaseStatus)> held(status, api->ReleaseStatus);
    throw std::runtime_error(api->GetErrorMessage(held.get()));
  }

  void Open() {
    folder = ModuleFolder();
    ort = LoadLocal(folder / kRuntimeFile, kRuntimeFile);
    const auto get_api = reinterpret_cast<decltype(&OrtGetApiBase)>(GetProcAddress(ort, "OrtGetApiBase"));
    const OrtApiBase* base = get_api ? get_api() : nullptr;
    api = base ? base->GetApi(ORT_API_VERSION) : nullptr;
    if (!api) throw std::runtime_error(std::string(kRuntimeFile) + " does not expose API " + std::to_string(ORT_API_VERSION));
    Check(api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "drum-ai", &env));
    Check(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory));
  }

  bool Prepare(std::string& error) {
    if (session && unavailable.empty()) return true;
    if (unavailable.empty()) {
      try {
        Open();
#ifndef _WIN32
        want_directml = false;
#endif
        if (want_directml) {
          try {
            Start(true);
          } catch (const std::exception& e) {
            Log("drum AI: DirectML setup failed, using the CPU: %s", e.what());
          }
        }
        if (!using_directml) Start(false);
        return true;
      } catch (const std::exception& e) {
        FailSetup(e);
      }
    }
    error = unavailable;
    return false;
  }

  void FailSetup(const std::exception& error) {
    unavailable = std::string("AI unavailable: ") + error.what();
    Log("drum AI: %s", unavailable.c_str());
  }

  void ResetSession() {
    if (session) api->ReleaseSession(session);
    session = nullptr;
  }

  ONNXTensorElementDataType Describe(bool input, std::string& name) {
    size_t count = 0;
    Check(input ? api->SessionGetInputCount(session, &count) : api->SessionGetOutputCount(session, &count));
    if (count != 1) throw std::runtime_error("unexpected Spleeter tensor count");

    OrtTypeInfo* info = nullptr;
    Check(input ? api->SessionGetInputTypeInfo(session, 0, &info) : api->SessionGetOutputTypeInfo(session, 0, &info));
    const std::unique_ptr<OrtTypeInfo, decltype(api->ReleaseTypeInfo)> held(info, api->ReleaseTypeInfo);
    const OrtTensorTypeAndShapeInfo* tensor = nullptr;
    Check(api->CastTypeInfoToTensorInfo(info, &tensor));
    if (!tensor) throw std::runtime_error("Spleeter input or output is not a tensor");
    size_t rank = 0;
    Check(api->GetDimensionsCount(tensor, &rank));
    if (rank != kShape.size()) throw std::runtime_error("unexpected Spleeter tensor rank");
    std::array<int64_t, kShape.size()> dimensions{};
    Check(api->GetDimensions(tensor, dimensions.data(), dimensions.size()));
    for (size_t i = 0; i < rank; ++i) {
      if (dimensions[i] >= 0 && dimensions[i] != kShape[i]) throw std::runtime_error("unexpected Spleeter tensor shape");
    }
    ONNXTensorElementDataType type;
    Check(api->GetTensorElementType(tensor, &type));
    if (type != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16 && type != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
      throw std::runtime_error("unsupported Spleeter tensor type");
    }
    OrtAllocator* allocator = nullptr;
    Check(api->GetAllocatorWithDefaultOptions(&allocator));
    char* text = nullptr;
    Check(input ? api->SessionGetInputName(session, 0, allocator, &text)
                : api->SessionGetOutputName(session, 0, allocator, &text));
    const auto free_name = [allocator](char* value) { allocator->Free(allocator, value); };
    const std::unique_ptr<char, decltype(free_name)> held_name(text, free_name);
    name = text;
    return type;
  }

  void Start(bool directml) {
    ResetSession();
    OrtSessionOptions* raw_options = nullptr;
    Check(api->CreateSessionOptions(&raw_options));
    const std::unique_ptr<OrtSessionOptions, decltype(api->ReleaseSessionOptions)> options(
        raw_options, api->ReleaseSessionOptions);
    Check(api->SetIntraOpNumThreads(options.get(), cpu_threads));
    if (directml) {
      if (!dml) dml = LoadLocal(folder / L"DirectML.dll", "DirectML.dll");
      using AppendDml = OrtStatus*(ORT_API_CALL*)(OrtSessionOptions*, int);
      const auto append = reinterpret_cast<AppendDml>(GetProcAddress(ort, "OrtSessionOptionsAppendExecutionProvider_DML"));
      if (!append) throw std::runtime_error("ONNX Runtime lacks the DirectML provider");
      Check(api->DisableMemPattern(options.get()));
      Check(api->SetSessionExecutionMode(options.get(), ORT_SEQUENTIAL));
      Check(append(options.get(), DirectMlAdapter()));
    }
    Check(api->CreateSession(env, ModelPath(folder).c_str(), options.get(), &session));
    input_type = Describe(true, input_name);
    output_type = Describe(false, output_name);
    using_directml = directml;
    Log("drum AI: session using %s", directml ? "DirectML" : "the CPU");
  }

  void Run(std::span<const float, kSamples> input, std::span<float, kSamples> output) {
    thread_local std::vector<uint16_t> half_input;
    void* data = const_cast<float*>(input.data());  // ORT treats an input tensor as read-only.
    size_t bytes = input.size_bytes();
    if (input_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16) {
      half_input.resize(input.size());
      std::transform(input.begin(), input.end(), half_input.begin(), Half::Encode);
      data = half_input.data();
      bytes = half_input.size() * sizeof(uint16_t);
    }
    OrtValue* raw_input = nullptr;
    Check(api->CreateTensorWithDataAsOrtValue(memory, data, bytes, kShape.data(), kShape.size(), input_type, &raw_input));
    const std::unique_ptr<OrtValue, decltype(api->ReleaseValue)> held_input(raw_input, api->ReleaseValue);
    const OrtValue* inputs[] = {raw_input};
    const char* input_names[] = {input_name.c_str()};
    const char* output_names[] = {output_name.c_str()};
    OrtValue* raw_output = nullptr;
    OrtStatus* status = api->Run(session, nullptr, input_names, inputs, 1, output_names, 1, &raw_output);
    const std::unique_ptr<OrtValue, decltype(api->ReleaseValue)> held_output(raw_output, api->ReleaseValue);
    Check(status);

    OrtTensorTypeAndShapeInfo* info = nullptr;
    Check(api->GetTensorTypeAndShape(raw_output, &info));
    const std::unique_ptr<OrtTensorTypeAndShapeInfo, decltype(api->ReleaseTensorTypeAndShapeInfo)> held_info(
        info, api->ReleaseTensorTypeAndShapeInfo);
    size_t count = 0;
    Check(api->GetTensorShapeElementCount(info, &count));
    if (count != output.size()) throw std::runtime_error("unexpected Spleeter output size");
    void* values = nullptr;
    Check(api->GetTensorMutableData(raw_output, &values));
    if (output_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16) {
      const auto* halves = static_cast<const uint16_t*>(values);
      std::transform(halves, halves + count, output.begin(), Half::Decode);
    } else {
      std::copy_n(static_cast<const float*>(values), count, output.begin());
    }
  }

  std::mutex queue;
  bool want_directml;
  int cpu_threads;
  bool using_directml = false, directml_ran = false;
  std::string unavailable, input_name, output_name;
  std::filesystem::path folder;
  HMODULE ort = nullptr, dml = nullptr;
  const OrtApi* api = nullptr;
  OrtEnv* env = nullptr;
  OrtMemoryInfo* memory = nullptr;
  OrtSession* session = nullptr;
  ONNXTensorElementDataType input_type{}, output_type{};
};

DrumAi::DrumAi(bool prefer_directml, int cpu_threads)
    : runtime_(std::make_unique<Runtime>(prefer_directml, cpu_threads)) {}

DrumAi::~DrumAi() = default;

std::string DrumAiAdapter() {
  std::wstring name;
  try {
    DirectMlAdapter(&name);
  } catch (const std::exception&) {
    return {};
  }
  const std::u8string s = std::filesystem::path(name).u8string();
  return std::string(s.begin(), s.end());
}

bool DrumAi::Available(std::string& error) {
  const std::lock_guard lock(runtime_->queue);
  return runtime_->Prepare(error);
}

bool DrumAi::UsesGpu() {
  const std::lock_guard lock(runtime_->queue);
  return runtime_->using_directml;
}

bool DrumAi::Separate(std::span<const float, kSamples> input, std::span<float, kSamples> output,
                      const std::atomic<bool>* cancel, std::string& error) {
  Runtime& r = *runtime_;
  std::unique_lock lock(r.queue);
  if (cancel && cancel->load()) return false;
  if (!r.Prepare(error)) return false;
  try {
    // DirectML requires serialized Run calls. Once on the CPU, songs can share the session concurrently.
    if (r.using_directml) {
      try {
        r.Run(input, output);
        r.directml_ran = true;
        return true;
      } catch (const std::exception& e) {
        if (r.directml_ran) throw;
        Log("drum AI: DirectML first run failed, using the CPU: %s", e.what());
        try {
          r.Start(false);
        } catch (const std::exception& cpu_error) {
          r.FailSetup(cpu_error);
          error = r.unavailable;
          return false;
        }
      }
    }
    lock.unlock();
    if (cancel && cancel->load()) return false;
    r.Run(input, output);
    return true;
  } catch (const std::exception& e) {
    error = std::string("AI failed: ") + e.what();
    return false;
  }
}

}  // namespace launcher
