#pragma once

// Which engine runs Sing's studio model, and what to download first. DirectML runs on any graphics card; NVIDIA's
// CUDA and TensorRT, on an NVIDIA card only, are several times faster but weigh gigabytes, so they are fetched only
// when chosen by name. Auto takes the fastest one already in place. An engine that failed to download or to load
// this time is passed over for the next one down (TensorRT, then CUDA, then DirectML), which is always there.
// Pure C++.

#include "../audio/audio_share.hpp"

namespace ampify::sing {

using audio::SingEngine;

struct EnginesInPlace {
    bool nvidia = false;    // an NVIDIA graphics card is in this computer
    bool cuda = false;      // the CUDA part is downloaded and checked
    bool tensorRt = false;  // and TensorRT's on top of it
};

// Engines that failed this time: their downloads or their loads.
struct EngineFailures {
    bool cuda = false;
    bool tensorRt = false;
};

struct EnginePlan {
    SingEngine run = SingEngine::DirectMl;    // the engine to load once nothing is left to download
    SingEngine fetch = SingEngine::Auto;      // the part to download first; Auto: nothing
};

inline EnginePlan PlanEngine(SingEngine asked, const EnginesInPlace& here, const EngineFailures& failed) {
    if (!here.nvidia || asked == SingEngine::DirectMl) return {};
    const bool tensorRtUsable = !failed.tensorRt && !failed.cuda;  // TensorRT leans on CUDA's libraries
    if (asked == SingEngine::TensorRt && tensorRtUsable) {
        return here.tensorRt ? EnginePlan{SingEngine::TensorRt} : EnginePlan{SingEngine::DirectMl, SingEngine::TensorRt};
    }
    if (asked == SingEngine::Auto && tensorRtUsable && here.tensorRt) return {SingEngine::TensorRt};
    if (failed.cuda) return {};
    if (here.cuda) return {SingEngine::Cuda};
    // CUDA asked by name, or TensorRT asked and failed: CUDA is fetched for the first, never on TensorRT's behalf.
    return asked == SingEngine::Cuda ? EnginePlan{SingEngine::DirectMl, SingEngine::Cuda} : EnginePlan{};
}

}  // namespace ampify::sing
