#include "sing_model.hpp"

#include <windows.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <optional>
#include <vector>

#include "../../core/kit/sing_pack.hpp"
#include "../../core/base/text_util.hpp"
#include "onnxruntime_c_api.h"

namespace ampify::win::sing {

namespace {


using GetApiBase_t = const OrtApiBase*(ORT_API_CALL*)();
using AppendDml_t = OrtStatus*(ORT_API_CALL*)(OrtSessionOptions*, int);

}  // namespace

struct OrtVocalModel::Handles {
    HMODULE directMl = nullptr;
    HMODULE runtime = nullptr;
    const OrtApi* api = nullptr;
    OrtEnv* env = nullptr;
    OrtSessionOptions* options = nullptr;
    OrtSession* session = nullptr;
    OrtMemoryInfo* memory = nullptr;
    OrtRunOptions* runOptions = nullptr;
    OrtIoBinding* binding = nullptr;
    // The tensors bound, around the caller's buffers: made again only when those move.
    OrtValue* input = nullptr;
    OrtValue* output = nullptr;
    const float* boundInput = nullptr;
    float* boundOutput = nullptr;
    std::int64_t shape[4] = {};  // [1, 4, bins, frames], the model's spec

    // Empty when the call succeeded, else ONNX Runtime's message. The status is released either way.
    std::string Check(OrtStatus* status) const {
        if (!status) return {};
        std::string message = api->GetErrorMessage(status);
        api->ReleaseStatus(status);
        return message.empty() ? "ONNX Runtime failed" : message;
    }

    ~Handles() {
        if (api) {
            if (binding) api->ReleaseIoBinding(binding);
            if (input) api->ReleaseValue(input);
            if (output) api->ReleaseValue(output);
            if (runOptions) api->ReleaseRunOptions(runOptions);
            if (memory) api->ReleaseMemoryInfo(memory);
            if (session) api->ReleaseSession(session);
            if (options) api->ReleaseSessionOptions(options);
            if (env) api->ReleaseEnv(env);
        }
        // The libraries stay loaded: DirectML keeps threads of its own that may outlive the session by a moment.
    }
};

namespace {

// DirectML first, by its full path, so ONNX Runtime finds this copy and not an older one in System32.
std::string LoadLibraries(const std::filesystem::path& folder, HMODULE& directMl, HMODULE& runtime) {
    directMl = LoadLibraryExW((folder / std::string(sing_pack::kDirectMlLibrary)).c_str(), nullptr,
                              LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!directMl) return "DirectML.dll could not be loaded (code " + std::to_string(GetLastError()) + ")";
    runtime = LoadLibraryExW((folder / std::string(sing_pack::kRuntimeLibrary)).c_str(), nullptr,
                             LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!runtime) return "onnxruntime.dll could not be loaded (code " + std::to_string(GetLastError()) + ")";
    return {};
}

// NVIDIA's ONNX Runtime and its CUDA libraries, from the `cuda` folder. cuDNN and TensorRT load parts of themselves
// by bare name, which Windows only looks for beside the program: loaded here first by full path, those names find
// them. The DirectML runtime's providers_shared.dll would be taken for this one's by the CUDA provider, which imports
// it by name: CUDA is refused when that copy is in the process (the DirectML runtime never loads it).
std::string LoadGpuLibraries(const std::filesystem::path& cuda, HMODULE& runtime) {
    if (HMODULE shared = GetModuleHandleW(L"onnxruntime_providers_shared.dll")) {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(shared, path, MAX_PATH);
        std::error_code ec;
        if (!std::filesystem::equivalent(path, cuda / "onnxruntime_providers_shared.dll", ec)) {
            return "another copy of onnxruntime_providers_shared.dll is loaded";
        }
    }
    std::vector<std::filesystem::path> first = {cuda / "onnxruntime_providers_shared.dll"};
    for (const char* part : {"cudnn_graph64_9.dll", "cudnn_ops64_9.dll", "cudnn_heuristic64_9.dll",
                             "cudnn_engines_runtime_compiled64_9.dll", "cudnn_engines_precompiled64_9.dll",
                             "cudnn_cnn64_9.dll", "cudnn_adv64_9.dll"}) {
        first.push_back(cuda / part);
    }
    std::error_code ec;
    for (const sing_pack::Entry& resource : sing_pack::kBuilderResources) {
        const std::filesystem::path path = cuda / std::string(resource.name);
        if (std::filesystem::is_regular_file(path, ec)) first.push_back(path);
    }
    for (const std::filesystem::path& path : first) {
        if (!LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) {
            return PathToUtf8(path.filename()) + " could not be loaded (code " + std::to_string(GetLastError()) + ")";
        }
    }
    runtime = LoadLibraryExW((cuda / std::string(sing_pack::kRuntimeLibrary)).c_str(), nullptr,
                             LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!runtime) return "NVIDIA's onnxruntime.dll could not be loaded (code " + std::to_string(GetLastError()) + ")";
    return {};
}

// TensorRT reads its cache folder through a narrow path: an ASCII one, or the folder's short name when the kit's path
// has other characters.
std::optional<std::string> AsciiPath(const std::filesystem::path& path) {
    std::wstring wide = path.wstring();
    const auto ascii = [](const std::wstring& text) {
        for (wchar_t c : text) {
            if (c >= 0x80) return false;
        }
        return true;
    };
    if (!ascii(wide)) {
        wchar_t shorter[MAX_PATH] = {};
        const DWORD length = GetShortPathNameW(wide.c_str(), shorter, MAX_PATH);
        if (length == 0 || length >= MAX_PATH) return std::nullopt;
        wide = shorter;
        if (!ascii(wide)) return std::nullopt;
    }
    std::string narrow;
    narrow.reserve(wide.size());
    for (wchar_t c : wide) narrow.push_back(static_cast<char>(c));
    return narrow;
}

std::filesystem::path TensorRtCache(const std::filesystem::path& folder, const ampify::sing::ModelSpec& spec) {
    return folder / std::string(sing_pack::kCudaFolder) / std::string(sing_pack::kTensorRtCache) / std::string(spec.id);
}

// TensorRT in half precision, its engines and timings kept in the model's cache folder; what it cannot run falls to
// CUDA, appended after it.
std::string AppendTensorRt(const OrtApi* api, OrtSessionOptions* options, const std::filesystem::path& cache) {
    std::error_code ec;
    std::filesystem::create_directories(cache, ec);
    const std::optional<std::string> path = AsciiPath(cache);
    if (!path) return "TensorRT cannot read a folder whose path has these characters";
    OrtTensorRTProviderOptionsV2* tensorRt = nullptr;
    OrtStatus* status = api->CreateTensorRTProviderOptions(&tensorRt);
    const char* keys[] = {"device_id", "trt_fp16_enable", "trt_engine_cache_enable", "trt_engine_cache_path",
                          "trt_timing_cache_enable", "trt_timing_cache_path"};
    const char* values[] = {"0", "1", "1", path->c_str(), "1", path->c_str()};
    if (!status) status = api->UpdateTensorRTProviderOptions(tensorRt, keys, values, std::size(keys));
    if (!status) status = api->SessionOptionsAppendExecutionProvider_TensorRT_V2(options, tensorRt);
    if (tensorRt) api->ReleaseTensorRTProviderOptions(tensorRt);
    if (!status) return {};
    std::string message = api->GetErrorMessage(status);
    api->ReleaseStatus(status);
    return "TensorRT: " + message;
}

// cuDNN picks its convolutions by heuristics rather than by timing them all, which made the first window take seconds.
std::string AppendCuda(const OrtApi* api, OrtSessionOptions* options) {
    OrtCUDAProviderOptionsV2* cuda = nullptr;
    OrtStatus* status = api->CreateCUDAProviderOptions(&cuda);
    const char* keys[] = {"device_id", "cudnn_conv_algo_search"};
    const char* values[] = {"0", "HEURISTIC"};
    if (!status) status = api->UpdateCUDAProviderOptions(cuda, keys, values, std::size(keys));
    if (!status) status = api->SessionOptionsAppendExecutionProvider_CUDA_V2(options, cuda);
    if (cuda) api->ReleaseCUDAProviderOptions(cuda);
    if (!status) return {};
    std::string message = api->GetErrorMessage(status);
    api->ReleaseStatus(status);
    return "CUDA: " + message;
}

// The graphics card that performs best (a laptop's discrete one, not its integrated one); the plain DirectML entry
// when this runtime does not take those options.
std::string AppendDirectMl(const OrtApi* api, OrtSessionOptions* options, HMODULE runtime) {
    const char* keys[] = {"performance_preference", "device_filter"};
    const char* values[] = {"high_performance", "gpu"};
    OrtStatus* status = api->SessionOptionsAppendExecutionProvider(options, "DML", keys, values, 2);
    if (!status) return {};
    api->ReleaseStatus(status);
    auto append = reinterpret_cast<AppendDml_t>(GetProcAddress(runtime, "OrtSessionOptionsAppendExecutionProvider_DML"));
    if (!append) return "this ONNX Runtime has no DirectML";
    status = append(options, 0);
    if (!status) return {};
    std::string message = api->GetErrorMessage(status);
    api->ReleaseStatus(status);
    return "no graphics card DirectML can use (" + message + ")";
}

}  // namespace

bool OrtVocalModel::TensorRtBuilt(const std::filesystem::path& folder, const ampify::sing::ModelSpec& spec) {
    return sing_pack::TensorRtBuilt(folder / std::string(sing_pack::kCudaFolder), spec.id);
}

std::unique_ptr<OrtVocalModel> OrtVocalModel::Load(const std::filesystem::path& folder,
                                                   const ampify::sing::ModelSpec& spec, std::string_view file,
                                                   audio::SingEngine engine, std::string& why) {
    std::unique_ptr<OrtVocalModel> model(new OrtVocalModel(spec));
    model->m_handles = std::make_unique<Handles>();
    Handles& h = *model->m_handles;
    h.shape[0] = 1;
    h.shape[1] = 4;
    h.shape[2] = static_cast<std::int64_t>(spec.bins);
    h.shape[3] = static_cast<std::int64_t>(spec.frames);
    const bool nvidia = engine == audio::SingEngine::Cuda || engine == audio::SingEngine::TensorRt;
    why = nvidia ? LoadGpuLibraries(folder / std::string(sing_pack::kCudaFolder), h.runtime)
                 : LoadLibraries(folder, h.directMl, h.runtime);
    if (!why.empty()) return nullptr;
    auto getApiBase = reinterpret_cast<GetApiBase_t>(GetProcAddress(h.runtime, "OrtGetApiBase"));
    h.api = getApiBase ? getApiBase()->GetApi(ORT_API_VERSION) : nullptr;
    if (!h.api) {
        why = "this ONNX Runtime does not offer version " + std::to_string(ORT_API_VERSION) + " of its interface";
        return nullptr;
    }
    why = h.Check(h.api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "ampify-sing", &h.env));
    if (why.empty()) why = h.Check(h.api->CreateSessionOptions(&h.options));
    // DirectML wants one run at a time and no memory pattern.
    if (why.empty() && !nvidia) why = h.Check(h.api->DisableMemPattern(h.options));
    if (why.empty()) why = h.Check(h.api->SetSessionExecutionMode(h.options, ORT_SEQUENTIAL));
    if (why.empty()) why = h.Check(h.api->SetSessionGraphOptimizationLevel(h.options, ORT_ENABLE_ALL));
    // A model whose time axis is free (named "frames") gets the window's length now: DirectML and TensorRT compile
    // static shapes.
    if (why.empty()) why = h.Check(h.api->AddFreeDimensionOverrideByName(h.options, "frames", h.shape[3]));
    if (why.empty() && engine == audio::SingEngine::TensorRt) {
        // Without its marker, the cache is a build cut short (Apple Music closed meanwhile) or another TensorRT's:
        // its engines are made again rather than read.
        if (!TensorRtBuilt(folder, spec)) {
            std::error_code ec;
            std::filesystem::remove_all(TensorRtCache(folder, spec), ec);
        }
        why = AppendTensorRt(h.api, h.options, TensorRtCache(folder, spec));
    }
    if (why.empty()) why = nvidia ? AppendCuda(h.api, h.options) : AppendDirectMl(h.api, h.options, h.runtime);
    if (why.empty()) {
        const std::filesystem::path path = folder / std::string(file);
        why = h.Check(h.api->CreateSession(h.env, path.c_str(), h.options, &h.session));
    }
    if (why.empty()) why = h.Check(h.api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &h.memory));
    if (why.empty()) why = h.Check(h.api->CreateRunOptions(&h.runOptions));
    if (why.empty()) why = h.Check(h.api->CreateIoBinding(h.session, &h.binding));
    if (!why.empty()) return nullptr;
    // The first run compiles the graph on the card (hundreds of ms, TensorRT's minutes the first time): done now, not
    // on the first song's time.
    std::vector<float> silence(spec.SpectrumSize(), 0.0f), vocals(spec.SpectrumSize());
    if (!model->Run(silence.data(), vocals.data())) {
        why = model->LastError();
        return nullptr;
    }
    model->Unbind();
    if (engine == audio::SingEngine::TensorRt) {
        std::ofstream(TensorRtCache(folder, spec) / std::string(sing_pack::kTensorRtBuilt))
            << sing_pack::kTensorRtPart.version << "\n";
    }
    return model;
}

OrtVocalModel::OrtVocalModel(const ampify::sing::ModelSpec& modelSpec) : VocalModel(modelSpec) {}

OrtVocalModel::~OrtVocalModel() = default;

// A CPU tensor of the model's shape around `data`, which ONNX Runtime reads or writes in place.
std::string OrtVocalModel::Wrap(float* data, OrtValue*& value) {
    Handles& h = *m_handles;
    if (value) h.api->ReleaseValue(value);
    value = nullptr;
    return h.Check(h.api->CreateTensorWithDataAsOrtValue(h.memory, data, spec.SpectrumSize() * sizeof(float), h.shape,
                                                         std::size(h.shape), ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                                                         &value));
}

void OrtVocalModel::Unbind() {
    Handles& h = *m_handles;
    h.api->ClearBoundInputs(h.binding);
    h.api->ClearBoundOutputs(h.binding);
    for (OrtValue** value : {&h.input, &h.output}) {
        if (*value) h.api->ReleaseValue(*value);
        *value = nullptr;
    }
    h.boundInput = nullptr;
    h.boundOutput = nullptr;
}

// Bound to the caller's buffers: the card's answer is copied straight into `vocals`, with no tensor made or freed
// per run. The input is bound again each run: binding is when ONNX Runtime copies it to the card.
bool OrtVocalModel::Run(const float* spectrum, float* vocals) {
    Handles& h = *m_handles;
    m_lastError.clear();
    if (spectrum != h.boundInput) {
        // ONNX Runtime reads an input in place: the cast does not let it write there.
        m_lastError = Wrap(const_cast<float*>(spectrum), h.input);
        h.boundInput = m_lastError.empty() ? spectrum : nullptr;
    }
    if (m_lastError.empty()) m_lastError = h.Check(h.api->BindInput(h.binding, "input", h.input));
    if (m_lastError.empty() && vocals != h.boundOutput) {
        m_lastError = Wrap(vocals, h.output);
        if (m_lastError.empty()) m_lastError = h.Check(h.api->BindOutput(h.binding, "output", h.output));
        h.boundOutput = m_lastError.empty() ? vocals : nullptr;
    }
    if (m_lastError.empty()) m_lastError = h.Check(h.api->RunWithBinding(h.session, h.runOptions, h.binding));
    return m_lastError.empty();
}

}  // namespace ampify::win::sing
