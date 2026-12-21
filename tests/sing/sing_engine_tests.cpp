#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/core/sing/engine_choice.hpp"
#include "../../src/core/sing/pace_watch.hpp"
#include "../../src/core/kit/sing_pack.hpp"
#include "../support.hpp"
#include "../test.hpp"

using ampify::audio::SingEngine;
using ampify::sing::EngineFailures;
using ampify::sing::EnginePlan;
using ampify::sing::EnginesInPlace;
using ampify::sing::PlanEngine;

namespace {

namespace pack = ampify::sing_pack;

bool Is(const EnginePlan& plan, SingEngine run, SingEngine fetch = SingEngine::Auto) {
    return plan.run == run && plan.fetch == fetch;
}

void WriteText(const std::filesystem::path& file, std::string_view text) { std::ofstream(file) << text << "\n"; }

// The CUDA part as ampify sing install cuda leaves it, and TensorRT's with the 4070's builder resource.
void FillCuda(const std::filesystem::path& folder) {
    for (const pack::Entry& entry : pack::kCudaEntries) WriteText(folder / std::string(entry.name), "dll");
    WriteText(folder / std::string(pack::kCudaPart.marker), pack::kCudaPart.version);
}

void FillTensorRt(const std::filesystem::path& folder) {
    for (const pack::Entry& entry : pack::kTensorRtEntries) WriteText(folder / std::string(entry.name), "dll");
    WriteText(folder / std::string(pack::BuilderResourceFor(8, 9).name), "dll");
    WriteText(folder / std::string(pack::kTensorRtPart.marker), pack::kTensorRtPart.version);
}

}  // namespace

TEST_CASE(SingEngine_AutoTakesTheFastestInPlaceAndNeverDownloads) {
    const EngineFailures none;

    CHECK(Is(PlanEngine(SingEngine::Auto, {true, true, true}, none), SingEngine::TensorRt));
    CHECK(Is(PlanEngine(SingEngine::Auto, {true, true, false}, none), SingEngine::Cuda));
    CHECK(Is(PlanEngine(SingEngine::Auto, {true, false, false}, none), SingEngine::DirectMl));
    CHECK(Is(PlanEngine(SingEngine::Auto, {false, true, true}, none), SingEngine::DirectMl));  // the card was changed
}

TEST_CASE(SingEngine_AnEngineAskedByNameIsDownloadedFirstOnAnNvidiaCardOnly) {
    const EngineFailures none;

    CHECK(Is(PlanEngine(SingEngine::Cuda, {true, false, false}, none), SingEngine::DirectMl, SingEngine::Cuda));
    CHECK(Is(PlanEngine(SingEngine::TensorRt, {true, true, false}, none), SingEngine::DirectMl, SingEngine::TensorRt));
    CHECK(Is(PlanEngine(SingEngine::Cuda, {true, true, true}, none), SingEngine::Cuda));
    CHECK(Is(PlanEngine(SingEngine::TensorRt, {false, false, false}, none), SingEngine::DirectMl));
    CHECK(Is(PlanEngine(SingEngine::DirectMl, {true, true, true}, none), SingEngine::DirectMl));
}

TEST_CASE(SingEngine_AFailedEngineGivesWayToTheNextOneDown) {
    const EnginesInPlace all{true, true, true};
    EngineFailures tensorRt;
    tensorRt.tensorRt = true;
    EngineFailures cuda;
    cuda.cuda = true;

    CHECK(Is(PlanEngine(SingEngine::TensorRt, all, tensorRt), SingEngine::Cuda));
    CHECK(Is(PlanEngine(SingEngine::Auto, all, tensorRt), SingEngine::Cuda));
    CHECK(Is(PlanEngine(SingEngine::TensorRt, all, cuda), SingEngine::DirectMl));  // TensorRT needs CUDA's libraries
    CHECK(Is(PlanEngine(SingEngine::Cuda, {true, false, false}, cuda), SingEngine::DirectMl));
    // TensorRT's download failed before CUDA's part came in: CUDA is not fetched on its behalf.
    CHECK(Is(PlanEngine(SingEngine::TensorRt, {true, false, false}, tensorRt), SingEngine::DirectMl));
}

TEST_CASE(SingEngine_APartIsReadyOnlyWithItsMarkerAndEveryFile) {
    ampify::test::ScratchDir empty("sing-cuda"), cuda("sing-cuda"), both("sing-cuda"), stale("sing-cuda"),
        noResource("sing-cuda");
    FillCuda(cuda.path());
    FillCuda(both.path());
    FillTensorRt(both.path());
    FillCuda(stale.path());
    WriteText(stale.path() / std::string(pack::kCudaPart.marker), "an older CUDA");
    FillCuda(noResource.path());
    FillTensorRt(noResource.path());
    std::filesystem::remove(noResource.path() / std::string(pack::BuilderResourceFor(8, 9).name));

    CHECK(!pack::CudaReady(empty.path()));
    CHECK(pack::CudaReady(cuda.path()));
    CHECK(!pack::TensorRtReady(cuda.path()));
    CHECK(pack::TensorRtReady(both.path()));
    CHECK(!pack::CudaReady(stale.path()));
    CHECK(!pack::TensorRtReady(noResource.path()));
    std::filesystem::remove(both.path() / std::string(pack::kCudaEntries[3].name));
    CHECK(!pack::TensorRtReady(both.path()));  // TensorRT leans on the CUDA part
}

TEST_CASE(SingEngine_TensorRtCountsAModelAsPreparedOnlyWithItsOwnMarkerOfThisVersion) {
    ampify::test::ScratchDir cuda("sing-cuda");
    CHECK(!pack::TensorRtBuilt(cuda.path(), "standard"));
    const std::filesystem::path standard = cuda.path() / std::string(pack::kTensorRtCache) / "standard";
    std::filesystem::create_directories(standard);
    WriteText(standard / std::string(pack::kTensorRtBuilt), pack::kTensorRtPart.version);
    CHECK(pack::TensorRtBuilt(cuda.path(), "standard"));
    CHECK(!pack::TensorRtBuilt(cuda.path(), "precise"));  // each model is prepared on its own
    WriteText(standard / std::string(pack::kTensorRtBuilt), "TensorRT 10.0");
    CHECK(!pack::TensorRtBuilt(cuda.path(), "standard"));  // another TensorRT prepares it again
}

TEST_CASE(SingEngine_DownloadSizeCountsOnlyWhatIsNotInPlace) {
    ampify::test::ScratchDir empty("sing-cuda"), cuda("sing-cuda");
    FillCuda(cuda.path());
    const std::uint64_t tensorRt = pack::Spans(pack::kTensorRtEntries) + pack::kBuilderResources[0].span;

    CHECK(pack::EngineDownloadSize(empty.path(), false) == pack::Spans(pack::kCudaEntries));
    CHECK(pack::EngineDownloadSize(empty.path(), true) == pack::Spans(pack::kCudaEntries) + tensorRt);
    CHECK(pack::EngineDownloadSize(cuda.path(), false) == 0);
    CHECK(pack::EngineDownloadSize(cuda.path(), true) == tensorRt);
}

TEST_CASE(SingEngine_TheBuilderResourceIsTheCardsGenerationOrPtx) {
    CHECK(pack::BuilderResourceFor(8, 9).name == "nvinfer_builder_resource_sm89_10.dll");
    CHECK(pack::BuilderResourceFor(12, 0).name == "nvinfer_builder_resource_sm120_10.dll");
    CHECK(pack::BuilderResourceFor(10, 0).name == "nvinfer_builder_resource_ptx_10.dll");
    CHECK(pack::BuilderResourceFor(6, 1).name == "nvinfer_builder_resource_ptx_10.dll");
}

// Each entry is a slice of its wheel: two slices of one wheel never overlap, and each holds at least a local header.
TEST_CASE(SingEngine_PinnedEntriesAreSeparateSlicesOfTheirWheels) {
    std::vector<const pack::Entry*> entries;
    for (const pack::Entry& entry : pack::kCudaEntries) entries.push_back(&entry);
    for (const pack::Entry& entry : pack::kTensorRtEntries) entries.push_back(&entry);
    for (const pack::Entry& entry : pack::kBuilderResources) entries.push_back(&entry);
    bool apart = true;
    for (const pack::Entry* a : entries) {
        CHECK(a->span > 30 + a->name.size());
        CHECK(a->sha256.size() == 64);
        for (const pack::Entry* b : entries) {
            if (a == b) continue;
            CHECK(a->name != b->name);
            const bool sameWheel = a->wheel == b->wheel;
            if (sameWheel && a->offset < b->offset + b->span && b->offset < a->offset + a->span) apart = false;
        }
    }
    CHECK(apart);
}

TEST_CASE(SingEngine_PaceWatchAveragesTheLastWindows) {
    ampify::sing::PaceWatch watch(0.4);
    const double before = watch.Average();
    for (double seconds : {0.1, 0.2, 0.3}) watch.Add(seconds);
    const double three = watch.Average();
    watch.Add(std::nan(""));
    for (int i = 0; i < 8; i++) watch.Add(0.05);

    CHECK(before == 0.0);
    CHECK_NEAR(three, 0.2, 1e-9);
    CHECK_NEAR(watch.Average(), 0.05, 1e-9);  // the oldest windows left the watch
}
