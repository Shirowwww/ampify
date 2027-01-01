#pragma once

// The pictures of other sites an element shows (ampify::IsRemoteImage). BitmapImage follows a redirect to any site, and
// the address it goes to can carry what the element knows: Ampify downloads them itself, and stays on the same host.

#if defined(AMPIFY_WITH_XAML)

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>

#include "../../core/base/journal.hpp"

namespace ampify::win {

// The picture of an image node, which alone holds it: one let go of before its file arrives gets nothing. Windows decodes
// it again when the node changes size, which it cannot do from memory (seen on 1.1795: the picture was gone at the next
// layout), so its file stays on disk as long as the node shows it.
struct RemotePicture {
    explicit RemotePicture(winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap) : bitmap(std::move(bitmap)) {}
    ~RemotePicture();
    RemotePicture(const RemotePicture&) = delete;
    RemotePicture& operator=(const RemotePicture&) = delete;

    winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap;
    std::filesystem::path file;  // empty until it is downloaded
};
using WantedPicture = std::shared_ptr<RemotePicture>;

// Downloads pictures into the folder `cache/.images` of `kit`, emptied at the first one: a crash leaves its files there.
class RemoteImages {
public:
    RemoteImages(Journal& journal, const std::filesystem::path& kit) : m_journal(&journal), m_folder(kit / "cache" / ".images") {}

    // Shows the picture at `address` in `wanted`, which stays empty when there is none. A redirect that is not followed
    // is told once in the journal, for `elementId`. Interface thread.
    void Load(const std::string& address, const WantedPicture& wanted, const std::string& elementId) const;

private:
    Journal* m_journal;
    std::filesystem::path m_folder;
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
