#pragma once

// Sing's studio voice remover on the graphics card: one of its models (src/core/sing/vocal_model.hpp) run by ONNX
// Runtime with DirectML, both loaded from the kit's `sing` folder, or with NVIDIA's CUDA or TensorRT from its `cuda`
// folder (src/core/kit/sing_pack.hpp). One window of the model's spectrum in, the voice's out. Loaded on a thread of its
// own, then run from Sing's worker thread only.

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include "../../core/audio/audio_share.hpp"
#include "../../core/sing/vocal_model.hpp"

struct OrtValue;  // ONNX Runtime's, at global scope as its C header declares it

namespace ampify::win::sing {

class OrtVocalModel final : public ampify::sing::VocalModel {
public:
    // Null with `why` filled when the libraries, the graphics card or the model cannot be used. `engine` is DirectML,
    // CUDA or TensorRT (Auto stands for DirectML). TensorRT builds its engine for the card the first time: minutes.
    static std::unique_ptr<OrtVocalModel> Load(const std::filesystem::path& folder, const ampify::sing::ModelSpec& spec,
                                               std::string_view file, audio::SingEngine engine, std::string& why);
    // Whether TensorRT built `spec`'s engine for this card already, so that loading it takes seconds.
    static bool TensorRtBuilt(const std::filesystem::path& folder, const ampify::sing::ModelSpec& spec);
    ~OrtVocalModel() override;
    OrtVocalModel(const OrtVocalModel&) = delete;
    OrtVocalModel& operator=(const OrtVocalModel&) = delete;

    bool Run(const float* spectrum, float* vocals) override;
    // The last run's failure, for the journal.
    const std::string& LastError() const { return m_lastError; }
private:
    explicit OrtVocalModel(const ampify::sing::ModelSpec& modelSpec);
    std::string Wrap(float* data, ::OrtValue*& value);
    void Unbind();
    struct Handles;
    std::unique_ptr<Handles> m_handles;
    std::string m_lastError;
};

}  // namespace ampify::win::sing
