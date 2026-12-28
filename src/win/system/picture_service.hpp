#pragma once

// PictureHost on Windows: draws the pictures of Ampify.picture, keeps them under cache\<id>\pictures\ of the kit, copies
// them and saves them under output\<id>\.

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../../core/ui/picture.hpp"

namespace ampify::win {

class PictureService final : public PictureHost {
public:
    // `window` gives a window of the calling thread, which Windows wants to take the clipboard.
    PictureService(std::filesystem::path kit, std::function<void*()> window) : m_kit(std::move(kit)), m_window(std::move(window)) {}

    std::optional<std::string> DrawPicture(const Picture& picture, const std::vector<std::string>& images,
                                           std::string* error) override;
    std::filesystem::path PicturesFolder(const std::string& elementId) override;
    bool CopyPicture(const std::string& png) override;
    bool SavePicture(const std::string& elementId, const std::string& name, const std::string& png,
                     std::string* error) override;

private:
    std::filesystem::path m_kit;
    std::function<void*()> m_window;
};

}  // namespace ampify::win
