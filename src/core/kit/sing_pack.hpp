#pragma once

// What the studio voice remover needs on top of Ampify, downloaded on first use into the kit's `sing` folder by
// `ampify sing install` (src/cli/sing.cpp), read by the audio process (src/win/audio/sing.cpp). Its parts, each
// fetched only when wanted: ONNX Runtime with DirectML (from its official Python wheel, which holds both libraries at
// a quarter of the NuGet packages' size), one file per vocal model, and NVIDIA's engines (further down). Every file
// is pinned by size and SHA-256: a file that differs is refused. A part is in place when its marker file holds its
// SHA-256 (or version), written once its files are checked; a part whose download changes is thus fetched again.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

namespace ampify::sing_pack {

struct Download {
    std::string_view name;  // file name in the downloads folder while it comes in
    std::string_view url;
    std::uint64_t size;
    std::string_view sha256;
};

inline constexpr Download kRuntime{
    "onnxruntime_directml-1.24.4-cp311-cp311-win_amd64.whl",
    "https://files.pythonhosted.org/packages/be/90/99566dc6398028e7691a5b12720fd85f757a0901818b84599d28abb3f085/"
    "onnxruntime_directml-1.24.4-cp311-cp311-win_amd64.whl",
    25106000, "96642a787e5a6f33bf043521c0f06eb1eb663f6b830e5862a2026d03f9c90543"};

// The wheel's entries kept, and the names they take in the `sing` folder.
inline constexpr std::string_view kRuntimeEntries[] = {"onnxruntime/capi/onnxruntime.dll",
                                                       "onnxruntime/capi/DirectML.dll",
                                                       "onnxruntime/capi/onnxruntime_providers_shared.dll"};
inline constexpr std::string_view kRuntimeLibrary = "onnxruntime.dll";
inline constexpr std::string_view kDirectMlLibrary = "DirectML.dll";
inline constexpr std::string_view kRuntimeMarker = "runtime.ready";

struct Model {
    std::string_view id;      // as src/core/sing/vocal_model.hpp's ModelSpec
    std::string_view file;    // in the `sing` folder
    std::string_view marker;  // in the `sing` folder, holds the download's SHA-256 once the file is in place
    Download download;
};

// UVR's MDX-Net Voc_FT with its weights in float16 (inputs and outputs float32), kept with Ampify's catalog: an output
// within -58 dB of the original's.
inline constexpr Model kStandard{
    "standard", "standard.onnx", "standard.ready",
    {"UVR-MDX-NET-Voc_FT-fp16.onnx",
     "https://github.com/Shirowwww/ampify-catalog/releases/download/sing-model-1/UVR-MDX-NET-Voc_FT-fp16.onnx",
     33401864, "44f9ccc018145b00ed8c6a7fb6ce331986c7c7ff62d3ddb5709c969be2604a7d"}};

// Kim's Mel-Band RoFormer (Kimberley Jensen's weights, ZFTurbo's code), exported for DirectML in float16.
inline constexpr Model kPrecise{
    "precise", "precise.onnx", "precise.ready",
    {"mel-band-roformer-kim-fp16.onnx",
     "https://github.com/Shirowwww/ampify-catalog/releases/download/sing-model-2/mel-band-roformer-kim-fp16.onnx",
     464862435, "944124cbf582161b37629fe5e6a127df10e031174c7b7bf87855a35e949a7ee3"}};

inline constexpr const Model* kModels[] = {&kStandard, &kPrecise};

inline const Model* FindModel(std::string_view id) {
    for (const Model* model : kModels) {
        if (model->id == id) return model;
    }
    return nullptr;
}

// Whether `marker` in `folder` holds `sha256`.
inline bool Marked(const std::filesystem::path& folder, std::string_view marker, std::string_view sha256) {
    std::ifstream in(folder / std::string(marker));
    std::string line;
    return in && std::getline(in, line) && line == sha256;
}

inline bool RuntimeReady(const std::filesystem::path& folder) {
    if (!Marked(folder, kRuntimeMarker, kRuntime.sha256)) return false;
    std::error_code ec;
    for (std::string_view entry : kRuntimeEntries) {
        const std::filesystem::path name = std::filesystem::path(std::string(entry)).filename();
        if (!std::filesystem::is_regular_file(folder / name, ec)) return false;
    }
    return true;
}

// The size too: a file cut short after its install (a full disk, a repair of the drive) would never be fetched again.
inline bool ModelReady(const std::filesystem::path& folder, const Model& model) {
    std::error_code ec;
    return Marked(folder, model.marker, model.download.sha256) &&
           std::filesystem::file_size(folder / std::string(model.file), ec) == model.download.size && !ec;
}

// Whether `folder` holds all `model` needs (the runtime and its file), and what using it still downloads, in bytes:
// one look at the folder for both.
struct Look {
    bool ready = false;
    std::uint64_t downloadSize = 0;
};

inline Look LookAt(const std::filesystem::path& folder, const Model& model) {
    const bool runtime = RuntimeReady(folder);
    const bool file = ModelReady(folder, model);
    return {runtime && file, (runtime ? 0 : kRuntime.size) + (file ? 0 : model.download.size)};
}

inline bool Ready(const std::filesystem::path& folder, const Model& model) { return LookAt(folder, model).ready; }

inline std::uint64_t DownloadSize(const std::filesystem::path& folder, const Model& model) {
    return LookAt(folder, model).downloadSize;
}

// NVIDIA's engines, fetched only when asked for, into the `cuda` folder inside `sing`: ONNX Runtime's GPU build (its
// onnxruntime.dll is not the DirectML one, hence a folder of its own) with the CUDA libraries it was built against, and
// TensorRT on top. Their wheels weigh several gigabytes, so each file is fetched alone from its wheel by byte range:
// from its local header to the end of its compressed data, pinned like any other file by its unpacked size and SHA-256.
struct Entry {
    std::string_view wheel;  // URL of the wheel holding it
    std::uint64_t offset;    // of its local header in the wheel
    std::uint64_t span;      // bytes from there to the end of its compressed data
    std::string_view name;   // in the `cuda` folder
    std::uint64_t size;
    std::string_view sha256;
};

inline constexpr std::string_view kOrtGpuWheel =
    "https://files.pythonhosted.org/packages/d2/07/036825cbe30f91ea8574a18a759beccd0ea31b7b71e17f6a9ee9304b51d2/"
    "onnxruntime_gpu-1.24.4-cp311-cp311-win_amd64.whl";
inline constexpr std::string_view kCudaRuntimeWheel =
    "https://files.pythonhosted.org/packages/30/a5/a515b7600ad361ea14bfa13fb4d6687abf500adc270f19e89849c0590492/"
    "nvidia_cuda_runtime_cu12-12.8.90-py3-none-win_amd64.whl";
inline constexpr std::string_view kCublasWheel =
    "https://files.pythonhosted.org/packages/74/65/d9db5b0754559f6ed279c4a6cf1192dbf581f7d01e5d3d2882f577936049/"
    "nvidia_cublas_cu12-12.8.5.5-py3-none-win_amd64.whl";
inline constexpr std::string_view kCufftWheel =
    "https://files.pythonhosted.org/packages/7d/ec/ce1629f1e478bb5ccd208986b5f9e0316a78538dd6ab1d0484f012f8e2a1/"
    "nvidia_cufft_cu12-11.3.3.83-py3-none-win_amd64.whl";
inline constexpr std::string_view kCudnnWheel =
    "https://files.pythonhosted.org/packages/39/6a/5e9910b2b2c9dcddee9aaef372b3db0f08b9f7eaf1d462f859461a79caf9/"
    "nvidia_cudnn_cu12-9.8.0.87-py3-none-win_amd64.whl";
inline constexpr std::string_view kTensorRtWheel =
    "https://pypi.nvidia.com/tensorrt-cu12-libs/tensorrt_cu12_libs-10.14.1.48-py2.py3-none-win_amd64.whl";

// ONNX Runtime first: its library is the one loaded. cuDNN loads its parts by name when it needs them.
inline constexpr Entry kCudaEntries[] = {
    {kOrtGpuWheel, 44652, 5599497, "onnxruntime.dll", 15431712,
     "844463e9d67973a002050179a5f19d4b9255d25c4d31fa520745222bc55f9e49"},
    {kOrtGpuWheel, 200009171, 12584, "onnxruntime_providers_shared.dll", 22040,
     "93f33380e5819cb9befbfe0e5212394dcb0c9983970c73a01bf51100bb1f13ee"},
    {kOrtGpuWheel, 5657987, 194351184, "onnxruntime_providers_cuda.dll", 312608800,
     "6a02338c8fcf9e913767c1eb57033959f69076567d5290cee59c541793d16354"},
    {kCublasWheel, 0, 87582607, "cublas64_12.dll", 113716224,
     "f3ca341456ca00d8780ce40bcec9fc8a61a6b0dfd799cba5bdc59adaaa82cab4"},
    {kCublasWheel, 87582607, 479761781, "cublasLt64_12.dll", 674670592,
     "6f7cb6c15cc81b5a18ac2d42bc20f2955c498e909dd87ab4bfdb73977e2c4d47"},
    {kCudaRuntimeWheel, 180, 174375, "cudart64_12.dll", 573952,
     "c2c9a9c22a9bcba90e261825968836787b331038047a26770cffb7a583c28344"},
    {kCudnnWheel, 166, 119654, "cudnn64_9.dll", 265760,
     "0edb24306db36121137a3150ac55015aee174d4582d5b807bd3220180a7a57db"},
    {kCudnnWheel, 119820, 186004291, "cudnn_adv64_9.dll", 253583928,
     "631af1130b27b4d14683c7da690dddec8e25ffe3097d498fbba7129faba1601c"},
    {kCudnnWheel, 186124111, 2937332, "cudnn_cnn64_9.dll", 4262456,
     "68c9f6bf98a5620a0bb0519c3997800ef2c7cb8979f17a60afcf82d341629c73"},
    {kCudnnWheel, 189061443, 370743673, "cudnn_engines_precompiled64_9.dll", 548927544,
     "59e71b3adae62186d3336ccbda6d0c8b14a3a0ef21694757e2b32e84fa840152"},
    {kCudnnWheel, 559805116, 17559827, "cudnn_engines_runtime_compiled64_9.dll", 25217568,
     "8671c24fc0debbd99c3dca57bfdf657f4c9490e2a009f641cfc2fcf7a1256180"},
    {kCudnnWheel, 577364943, 847769, "cudnn_graph64_9.dll", 2239520,
     "22c21907fb2108259cb25738156f4459c12c0a001715bbb6d5aafac150060e85"},
    {kCudnnWheel, 578212712, 19592417, "cudnn_heuristic64_9.dll", 55919648,
     "5378e50729665245fa5abe89c729b782de686675e9bd6319cda1a3165d9492e6"},
    {kCudnnWheel, 597805129, 86779360, "cudnn_ops64_9.dll", 116958752,
     "080c2bb37e9d1fdd585cdd53fdbb23c0478b99610a19f8bba512b596b1e302fe"},
    {kCufftWheel, 166, 192103811, "cufft64_11.dll", 276121600,
     "f4fea9227b14843894ad5436725f9638b172171142c95291fc6ae7a493248221"},
};

inline constexpr Entry kTensorRtEntries[] = {
    {kOrtGpuWheel, 200021755, 324677, "onnxruntime_providers_tensorrt.dll", 847432,
     "befda48a12ceeee0033ba284ae1fa17a3f221fd5af245d22b71da81cd9a75a06"},
    {kTensorRtWheel, 16642, 1268668, "nvonnxparser_10.dll", 3069040,
     "702a9de2a4282a4e08875a31f6e08256c2dbb11ed7f054f38cbdd746e52a14d8"},
    {kTensorRtWheel, 493579265, 222285450, "nvinfer_10.dll", 432108144,
     "19add82021f3e5e84eb4c85bf3fc56137bc8fc4932ba1baa694285a7ee27bf80"},
};

// TensorRT builds a card's engine with the kernels of that card's generation: one of these is fetched, the one of the
// card's compute capability, or the PTX one that the driver compiles for any other.
inline constexpr Entry kBuilderResources[] = {
    {kTensorRtWheel, 715864715, 286090909, "nvinfer_builder_resource_ptx_10.dll", 488163952,
     "282ac072fb46fdc8676cf3e39be375957dd0de00f7c4e189ff37f08538218fcb"},
    {kTensorRtWheel, 1781391410, 97767177, "nvinfer_builder_resource_sm75_10.dll", 157635696,
     "92a1928ff0715a8eca415cba4c39dd58e82abf168761c16c88c092e521523be8"},
    {kTensorRtWheel, 1170987731, 171525116, "nvinfer_builder_resource_sm80_10.dll", 256759408,
     "c3aaeaa57e794f86a4cd65c0707a0863659714d17ea419cd944048dc16ff034c"},
    {kTensorRtWheel, 1622290898, 159100512, "nvinfer_builder_resource_sm86_10.dll", 241579120,
     "737215fac9588a6ece597f5b92f98d8bc77969b39262c089de37d1152891e695"},
    {kTensorRtWheel, 1001955624, 169031266, "nvinfer_builder_resource_sm89_10.dll", 254356592,
     "cdfce4cdf09b3c1841df90769d75433628848eb26a4cf4737049354a3c2338a7"},
    {kTensorRtWheel, 1285310, 492293955, "nvinfer_builder_resource_sm90_10.dll", 661620848,
     "6eb2ad734599d700ec8c96e3586c35d374f58d0f187b6d10c6a52e3ac4860539"},
    {kTensorRtWheel, 1363619573, 258671325, "nvinfer_builder_resource_sm120_10.dll", 377526896,
     "ea3484d2744378fee2cb5b106a6003a85d6fcd3ab6b4061958f16425be73f2be"},
};

// The folder of the engines, inside `sing`, and where TensorRT keeps the engines it built for this card.
inline constexpr std::string_view kCudaFolder = "cuda";
inline constexpr std::string_view kTensorRtCache = "tensorrt-cache";

// A part's marker holds its version: a part whose pins change is fetched again.
struct Part {
    std::string_view id;  // as `ampify sing install <id>`
    std::string_view marker;
    std::string_view version;
};
inline constexpr Part kCudaPart{"cuda", "cuda.ready", "onnxruntime-gpu 1.24.4, CUDA 12.8, cuDNN 9.8"};
inline constexpr Part kTensorRtPart{"tensorrt", "tensorrt.ready", "TensorRT 10.14.1"};

// The builder resource for a card of compute capability major.minor (sm89: 8.9).
inline const Entry& BuilderResourceFor(int major, int minor) {
    const std::string name = "nvinfer_builder_resource_sm" + std::to_string(major) + std::to_string(minor) + "_10.dll";
    for (const Entry& entry : kBuilderResources) {
        if (entry.name == name) return entry;
    }
    return kBuilderResources[0];
}

inline bool CudaReady(const std::filesystem::path& cuda) {
    if (!Marked(cuda, kCudaPart.marker, kCudaPart.version)) return false;
    std::error_code ec;
    for (const Entry& entry : kCudaEntries) {
        if (!std::filesystem::is_regular_file(cuda / std::string(entry.name), ec)) return false;
    }
    return true;
}

// TensorRT runs on top of the CUDA part, with one builder resource.
inline bool TensorRtReady(const std::filesystem::path& cuda) {
    if (!CudaReady(cuda) || !Marked(cuda, kTensorRtPart.marker, kTensorRtPart.version)) return false;
    std::error_code ec;
    for (const Entry& entry : kTensorRtEntries) {
        if (!std::filesystem::is_regular_file(cuda / std::string(entry.name), ec)) return false;
    }
    for (const Entry& entry : kBuilderResources) {
        if (std::filesystem::is_regular_file(cuda / std::string(entry.name), ec)) return true;
    }
    return false;
}

// Whether TensorRT built model `id`'s engine for this card already, so that loading it takes seconds rather than
// minutes: the marker in the model's cache folder holds the TensorRT version that built it.
inline constexpr std::string_view kTensorRtBuilt = "built";
inline bool TensorRtBuilt(const std::filesystem::path& cuda, std::string_view id) {
    return Marked(cuda / std::string(kTensorRtCache) / std::string(id), kTensorRtBuilt, kTensorRtPart.version);
}

template <std::size_t N>
constexpr std::uint64_t Spans(const Entry (&entries)[N]) {
    std::uint64_t total = 0;
    for (const Entry& entry : entries) total += entry.span;
    return total;
}

// What fetching the CUDA part, or TensorRT with it, downloads while not in place. The builder resource depends on the
// card, which only CUDA can tell: the PTX one, the largest a card of these years takes, stands for it.
inline std::uint64_t EngineDownloadSize(const std::filesystem::path& cuda, bool tensorRt) {
    std::uint64_t size = CudaReady(cuda) ? 0 : Spans(kCudaEntries);
    if (tensorRt && !TensorRtReady(cuda)) size += Spans(kTensorRtEntries) + kBuilderResources[0].span;
    return size;
}

}  // namespace ampify::sing_pack
