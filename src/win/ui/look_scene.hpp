#pragma once
// A small drawing of Apple Music's window in the look it is given (core/theme/look.hpp): its sidebar, an album, its
// playback bar, then its full-screen and mini players. The Look tab shows in it what a choice would do.

#if defined(AMPIFY_WITH_XAML)

#include <chrono>
#include <memory>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../../core/theme/look.hpp"

namespace ampify::win {

class LookScene : public std::enable_shared_from_this<LookScene> {
public:
    enum class View { Album, FullScreen, Mini };

    // With its three views, or the album alone in a picture `height` high.
    explicit LookScene(double width);
    LookScene(double width, double height);

    winrt::Microsoft::UI::Xaml::FrameworkElement Root() const { return m_root; }
    // The window goes over to `look`: its boxes slide, its colours blend. At once the first time, or with Windows'
    // animation effects off.
    void Show(const theme::Look& look);
    void Turn(View view);

private:
    struct Inks;
    LookScene(double width, double height, bool whole);
    void DrawAlbum();
    void DrawFullScreen();
    void DrawMini();
    void Paint(const theme::Look& look, const theme::SceneBoxes& boxes);
    void Step();

    double m_width;
    double m_height;
    double m_unit;   // a pixel of the drawing as it is thought, at 340 wide
    double m_scale;  // how many of a real window's pixels one of the drawing stands for
    winrt::Microsoft::UI::Xaml::Controls::Border m_root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Grid m_album{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Grid m_full{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Grid m_mini{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_sidebar{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_page{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_bar{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_card{nullptr};
    winrt::Microsoft::UI::Xaml::FrameworkElement m_under{nullptr};   // the line under the buttons, bar centred
    winrt::Microsoft::UI::Xaml::FrameworkElement m_beside{nullptr};  // the line beside them
    std::shared_ptr<Inks> m_inks;

    bool m_shown = false;
    theme::Look m_look;         // on screen now
    theme::SceneBoxes m_boxes;
    theme::Look m_from;
    theme::SceneBoxes m_fromBoxes;
    theme::Look m_to;
    theme::SceneBoxes m_toBoxes;
    std::chrono::steady_clock::time_point m_start{};
    winrt::Microsoft::UI::Xaml::Media::CompositionTarget::Rendering_revoker m_frames;
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
