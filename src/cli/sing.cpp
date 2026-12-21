// `ampify sing install | status [standard | precise | cuda | tensorrt] | remove`: the files the studio voice remover
// needs for one of its models, or for NVIDIA's engines (src/core/kit/sing_pack.hpp), kept in the kit's `sing` folder. The
// audio process runs `install` when studio mode is first asked for with that model or engine.

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "../core/sing/engine_choice.hpp"
#include "../core/kit/sing_pack.hpp"
#include "archive.hpp"
#include "internal.hpp"
#include "kit.hpp"
#include "platform.hpp"
#include "sha256.hpp"
#include "zip_piece.hpp"

namespace ampify::cli {

namespace {

namespace fs = std::filesystem;

fs::path SingFolder(const Context& ctx) { return ctx.kit.Root() / "sing"; }

// A stalled connection gives up after this; the precise model still comes in over 2.1 Mbit/s.
constexpr int kDownloadLimitSeconds = 30 * 60;

void RemoveQuietly(const fs::path& path) {
    std::error_code ec;
    fs::remove_all(path, ec);
}

// Downloads one file to the downloads folder and checks its size and SHA-256. Empty on success, else why not.
std::string Fetch(const Context& ctx, const sing_pack::Download& item, fs::path& file) {
    std::error_code ec;
    fs::create_directories(ctx.kit.Downloads(), ec);
    file = ctx.kit.Downloads() / std::string(item.name);
    fs::path part = file;
    part += ".part";
    RemoveQuietly(part);
    std::string error;
    if (!platform::DownloadHttps(std::string(item.url), part, error, kDownloadLimitSeconds)) return error;
    const std::uintmax_t size = fs::file_size(part, ec);
    const std::optional<std::string> digest = Sha256File(part);
    if (ec || size != item.size || !digest || *digest != item.sha256) {
        RemoveQuietly(part);
        return std::string(item.name) + ": size or SHA-256 differs from the expected one, file refused";
    }
    RemoveQuietly(file);
    fs::rename(part, file, ec);
    return ec ? ec.message() : std::string();
}

// The libraries of the wheel, copied into `staging`.
std::string UnpackRuntime(const fs::path& wheel, const fs::path& staging) {
    const fs::path unpacked = staging / ".wheel";
    std::error_code ec;
    fs::create_directories(unpacked, ec);
    std::string error;
    if (!platform::ExtractZip(wheel, unpacked, error)) return error;
    if (ContainsLink(unpacked)) return "symbolic link not allowed in the wheel";
    for (std::string_view entry : sing_pack::kRuntimeEntries) {
        const fs::path from = unpacked / fs::path(std::string(entry));
        fs::copy_file(from, staging / from.filename(), fs::copy_options::overwrite_existing, ec);
        if (ec) return std::string(entry) + ": " + ec.message();
    }
    RemoveQuietly(unpacked);
    return {};
}

// Files of older packs, from before each part had its own marker.
constexpr std::string_view kOldFiles[] = {"ready.txt", "vocals.onnx"};

// The runtime, unless it is in place: the wheel's libraries into `folder`, then its marker.
std::string InstallRuntime(const Context& ctx, const fs::path& folder) {
    if (sing_pack::RuntimeReady(folder)) return {};
    fs::path wheel;
    std::string error = Fetch(ctx, sing_pack::kRuntime, wheel);
    if (!error.empty()) return error;
    const fs::path staging = ctx.kit.Root() / ".sing.staging";
    RemoveQuietly(staging);
    std::error_code ec;
    fs::create_directories(staging, ec);
    error = UnpackRuntime(wheel, staging);
    RemoveQuietly(folder / std::string(sing_pack::kRuntimeMarker));
    for (std::string_view entry : sing_pack::kRuntimeEntries) {
        if (!error.empty()) break;
        const fs::path name = fs::path(std::string(entry)).filename();
        fs::copy_file(staging / name, folder / name, fs::copy_options::overwrite_existing, ec);
        if (ec) error = Utf8(name) + ": " + ec.message();
    }
    if (error.empty()) {
        std::ofstream(folder / std::string(sing_pack::kRuntimeMarker)) << sing_pack::kRuntime.sha256 << "\n";
    }
    RemoveQuietly(staging);
    RemoveQuietly(wheel);
    return error;
}

// The model's file, unless it is in place, then its marker.
std::string InstallModel(const Context& ctx, const fs::path& folder, const sing_pack::Model& model) {
    if (sing_pack::ModelReady(folder, model)) return {};
    fs::path file;
    std::string error = Fetch(ctx, model.download, file);
    if (error.empty()) {
        RemoveQuietly(folder / std::string(model.marker));
        std::error_code ec;
        fs::copy_file(file, folder / std::string(model.file), fs::copy_options::overwrite_existing, ec);
        if (ec) error = std::string(model.file) + ": " + ec.message();
        else std::ofstream(folder / std::string(model.marker)) << model.download.sha256 << "\n";
    }
    RemoveQuietly(file);
    return error;
}

int SingInstall(Context& ctx, const sing_pack::Model& model) {
    const fs::path folder = SingFolder(ctx);
    if (sing_pack::Ready(folder, model)) {
        ctx.out << "Sing's " << model.id << " files are already in " << Utf8(folder) << "\n";
        return 0;
    }
    std::error_code ec;
    fs::create_directories(folder, ec);
    for (std::string_view old : kOldFiles) RemoveQuietly(folder / std::string(old));
    std::string error = InstallRuntime(ctx, folder);
    if (error.empty()) error = InstallModel(ctx, folder, model);
    if (!error.empty()) return Failure(ctx, error);
    ctx.out << "Sing's " << model.id << " files installed in " << Utf8(folder) << "\n";
    return 0;
}

bool Matches(const fs::path& file, const sing_pack::Entry& entry) {
    std::error_code ec;
    if (fs::file_size(file, ec) != entry.size || ec) return false;
    const std::optional<std::string> digest = Sha256File(file);
    return digest && *digest == entry.sha256;
}

// The file the piece unpacked to, wherever its path in the wheel put it.
fs::path FindUnpacked(const fs::path& unpacked, std::string_view name) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(unpacked, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec) && it->path().filename() == fs::path(std::string(name))) return it->path();
    }
    return {};
}

// One entry into `cuda`, unless it is there with its pinned size and SHA-256: its bytes fetched from its wheel, closed
// into a zip of that one file, unpacked and checked. Its piece is named after it, which DownloadProgress counts.
std::string InstallEntry(const Context& ctx, const sing_pack::Entry& entry, const fs::path& cuda) {
    const fs::path target = cuda / std::string(entry.name);
    if (Matches(target, entry)) return {};
    std::error_code ec;
    fs::create_directories(ctx.kit.Downloads(), ec);
    const fs::path piece = ctx.kit.Downloads() / (std::string(entry.name) + ".part");
    const fs::path unpacked = ctx.kit.Downloads() / ("." + std::string(entry.name) + ".unpacked");
    RemoveQuietly(piece);
    RemoveQuietly(unpacked);
    std::string error, name;
    if (!platform::DownloadHttpsRange(std::string(entry.wheel), entry.offset, entry.span, piece, error,
                                      kDownloadLimitSeconds)) {
        return error;
    }
    error = CloseZipPiece(piece, name);
    if (error.empty()) {
        fs::create_directories(unpacked, ec);
        if (!platform::ExtractZip(piece, unpacked, error)) error = std::string(entry.name) + ": " + error;
    }
    if (error.empty() && ContainsLink(unpacked)) error = "symbolic link not allowed in " + std::string(entry.name);
    const fs::path file = error.empty() ? FindUnpacked(unpacked, entry.name) : fs::path();
    if (error.empty() && (file.empty() || !Matches(file, entry))) {
        error = std::string(entry.name) + ": size or SHA-256 differs from the expected one, file refused";
    }
    if (error.empty()) {
        RemoveQuietly(target);
        fs::rename(file, target, ec);
        if (ec) error = std::string(entry.name) + ": " + ec.message();
    }
    RemoveQuietly(piece);
    RemoveQuietly(unpacked);
    return error;
}

// A part's entries into `cuda`, then its marker: a part cut short keeps no marker, and the next install finishes it.
template <typename Entries>
std::string InstallPart(const Context& ctx, const sing_pack::Part& part, const Entries& entries, const fs::path& cuda) {
    std::error_code ec;
    fs::create_directories(cuda, ec);
    RemoveQuietly(cuda / std::string(part.marker));
    for (const sing_pack::Entry* entry : entries) {
        ctx.out << "  " << entry->name << " (" << entry->span / 1000000 << " MB)\n";
        const std::string error = InstallEntry(ctx, *entry, cuda);
        if (!error.empty()) return error;
    }
    std::ofstream marker(cuda / std::string(part.marker));
    marker << part.version << "\n";
    marker.close();
    if (!marker) return std::string(part.marker) + ": cannot be written in " + Utf8(cuda);
    return {};
}

std::string InstallCuda(const Context& ctx, const fs::path& cuda) {
    if (sing_pack::CudaReady(cuda)) return {};
    std::vector<const sing_pack::Entry*> entries;
    for (const sing_pack::Entry& entry : sing_pack::kCudaEntries) entries.push_back(&entry);
    return InstallPart(ctx, sing_pack::kCudaPart, entries, cuda);
}

// On top of CUDA, whose runtime tells the card's generation, hence which builder resource TensorRT takes.
std::string InstallTensorRt(const Context& ctx, const fs::path& cuda) {
    std::string error = InstallCuda(ctx, cuda);
    if (!error.empty() || sing_pack::TensorRtReady(cuda)) return error;
    const auto capability = platform::CudaCapability(cuda / "cudart64_12.dll");
    if (!capability) return "CUDA finds no NVIDIA graphics card it can use (its driver may be too old)";
    std::vector<const sing_pack::Entry*> entries;
    for (const sing_pack::Entry& entry : sing_pack::kTensorRtEntries) entries.push_back(&entry);
    entries.push_back(&sing_pack::BuilderResourceFor(capability->first, capability->second));
    return InstallPart(ctx, sing_pack::kTensorRtPart, entries, cuda);
}

int EngineInstall(Context& ctx, bool tensorRt) {
    const fs::path cuda = SingFolder(ctx) / std::string(sing_pack::kCudaFolder);
    const char* name = tensorRt ? "TensorRT" : "CUDA";
    if (tensorRt ? sing_pack::TensorRtReady(cuda) : sing_pack::CudaReady(cuda)) {
        ctx.out << name << " is already in " << Utf8(cuda) << "\n";
        return 0;
    }
    const std::string error = tensorRt ? InstallTensorRt(ctx, cuda) : InstallCuda(ctx, cuda);
    if (!error.empty()) return Failure(ctx, error);
    ctx.out << name << " installed in " << Utf8(cuda) << "\n";
    return 0;
}

const char* EngineName(audio::SingEngine engine) {
    switch (engine) {
        case audio::SingEngine::DirectMl: return "DirectML";
        case audio::SingEngine::Cuda: return "CUDA";
        case audio::SingEngine::TensorRt: return "TensorRT";
        default: return "auto";
    }
}

std::string MegaBytes(std::uint64_t bytes) { return std::to_string((bytes + 500000) / 1000000) + " MB"; }

// What is in place, which engine Auto takes, and what Apple Music runs now when it runs.
int SingStatus(Context& ctx) {
    const fs::path folder = SingFolder(ctx);
    const fs::path cuda = folder / std::string(sing_pack::kCudaFolder);
    ctx.out << "Sing's studio files in " << Utf8(folder) << "\n";
    for (const sing_pack::Model* model : sing_pack::kModels) {
        const std::uint64_t size = sing_pack::DownloadSize(folder, *model);
        ctx.out << "  " << model->id << " model: " << (size == 0 ? "installed" : "not installed, " + MegaBytes(size))
                << "\n";
    }
    const bool cudaReady = sing_pack::CudaReady(cuda);
    const bool tensorRtReady = sing_pack::TensorRtReady(cuda);
    ctx.out << "  CUDA: " << (cudaReady ? "installed" : "not installed, " + MegaBytes(
        sing_pack::EngineDownloadSize(cuda, false))) << "\n";
    ctx.out << "  TensorRT: " << (tensorRtReady ? "installed" : "not installed, about " + MegaBytes(
        sing_pack::EngineDownloadSize(cuda, true) - sing_pack::EngineDownloadSize(cuda, false))) << "\n";
    // Auto takes TensorRT only for a model it prepared already: the first time, it is picked by name.
    const bool nvidia = cudaReady && platform::CudaCapability(cuda / "cudart64_12.dll").has_value();
    for (const sing_pack::Model* model : sing_pack::kModels) {
        const bool built = tensorRtReady && sing_pack::TensorRtBuilt(cuda, model->id);
        const sing::EnginePlan plan = sing::PlanEngine(audio::SingEngine::Auto, {nvidia, cudaReady, built}, {});
        ctx.out << "  Auto runs the " << model->id << " model with " << EngineName(plan.run) << "\n";
    }
    audio::SingRequest request;
    audio::SingStatus status;
    if (!platform::ReadSingLive(request, status)) {
        ctx.out << "Apple Music: not running\n";
    } else if (status.mode != audio::SingMode::Studio || status.engine == audio::SingEngine::Auto) {
        ctx.out << "Apple Music: studio mode not running (engine asked: " << EngineName(request.engine) << ")\n";
    } else {
        ctx.out << "Apple Music: studio mode on " << EngineName(status.engine) << ", "
                << (status.windowMs > 0 ? std::to_string(static_cast<int>(status.windowMs + 0.5)) + " ms a window"
                                        : std::string("no window timed yet"))
                << " (engine asked: " << EngineName(request.engine) << ")\n";
    }
    return 0;
}

}  // namespace

constexpr const char* kUsage = "ampify sing install | status [standard | precise | cuda | tensorrt] | remove";

int CmdSing(Context& ctx) {
    const std::vector<std::string>& args = ctx.options.positional;
    const std::string what = args.size() > 1 ? args[1] : "status";
    const std::string part = args.size() > 2 ? args[2] : "";
    if (what == "remove") {
        RemoveQuietly(SingFolder(ctx));
        ctx.out << "Sing's studio files removed\n";
        return 0;
    }
    if (what == "status" && part.empty()) return SingStatus(ctx);
    const fs::path cuda = SingFolder(ctx) / std::string(sing_pack::kCudaFolder);
    if (part == "cuda" || part == "tensorrt") {
        const bool tensorRt = part == "tensorrt";
        if (what == "install") return EngineInstall(ctx, tensorRt);
        if (what != "status") return Usage(ctx, kUsage);
        const bool ready = tensorRt ? sing_pack::TensorRtReady(cuda) : sing_pack::CudaReady(cuda);
        ctx.out << (ready ? "installed" : "not installed") << "\n";
        return 0;
    }
    const sing_pack::Model* model = sing_pack::FindModel(part.empty() ? "standard" : part);
    if (!model) return Usage(ctx, kUsage);
    if (what == "install") return SingInstall(ctx, *model);
    if (what == "status") {
        ctx.out << (sing_pack::Ready(SingFolder(ctx), *model) ? "installed" : "not installed") << "\n";
        return 0;
    }
    return Usage(ctx, kUsage);
}

}  // namespace ampify::cli
