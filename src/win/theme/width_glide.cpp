#include "width_glide.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <vector>

#include <winrt/Windows.Foundation.h>

namespace xaml = winrt::Microsoft::UI::Xaml;

namespace ampify::win {
namespace {

// A frame writes the width only once it moved this many pixels of the screen. Each write lays the line out again and
// redraws what lies over it (a theme's glass blurs it again): a line growing a few pixels a second, written at every
// frame, cost a whole core for changes no eye could see. Half a pixel still moves it smoothly, antialiased.
constexpr double kLeastPixels = 0.5;

}  // namespace

WidthGlides::WidthGlides() : m_presence([this](bool seen) {
                                 if (!seen) Settle();
                             }) {}

WidthGlides::~WidthGlides() {
    for (auto& [id, glide] : m_glides) Release(glide);
}

void WidthGlides::Write(theme::NodeId id, const xaml::FrameworkElement& element, double ms) noexcept {
    try {
        auto known = m_glides.find(id);
        if (ms <= 0) {
            if (known != m_glides.end()) {
                Release(known->second);
                m_glides.erase(known);
            }
            return;
        }
        if (known != m_glides.end()) {
            known->second.capMs = ms;
            return;
        }
        Glide& glide = m_glides[id];
        glide.element = winrt::make_weak(element);
        glide.capMs = ms;
        glide.token = element.RegisterPropertyChangedCallback(
            xaml::FrameworkElement::WidthProperty(),
            [this, id](const xaml::DependencyObject&, const xaml::DependencyProperty&) { OnWidth(id); });
        OnWidth(id);
    } catch (...) {
        m_glides.erase(id);
    }
}

void WidthGlides::OnWidth(theme::NodeId id) noexcept {
    if (m_writing) return;
    auto found = m_glides.find(id);
    if (found == m_glides.end()) return;
    Glide& glide = found->second;
    xaml::FrameworkElement element = glide.element.get();
    if (!element) return;
    double width = 0;
    double room = 0;
    try {
        width = element.Width();
        if (auto parent = element.Parent().try_as<xaml::FrameworkElement>()) room = parent.ActualWidth();
        if (auto root = element.XamlRoot(); root && root.RasterizationScale() > 0) {
            glide.step = kLeastPixels / root.RasterizationScale();
        }
    } catch (...) {
        return;  // an element on its way out: Apple's width stays as it is
    }
    Show(glide, glide.ease.Written(width, room, glide.capMs, Clock::now()));
    if (glide.ease.Moving()) Listen();
}

void WidthGlides::Listen() noexcept {
    if (m_frames) return;
    if (!InterfacePresence().Seen()) return Settle();
    try {
        m_frames = xaml::Media::CompositionTarget::Rendering(winrt::auto_revoke,
                                                             [this](auto&&, auto&&) { Step(); });
    } catch (...) {
        Settle();  // no frame events: the widths jump as before
    }
}

// Every line at Apple's last width at once, and no more frames until the next glide.
void WidthGlides::Settle() noexcept {
    m_frames.revoke();
    for (auto& [id, glide] : m_glides) Show(glide, glide.ease.End());
}

// One frame: each glide moves on, linearly, as a progress line does; the frame events stop once none moves.
void WidthGlides::Step() noexcept {
    Clock::time_point now = Clock::now();
    bool any = false;
    for (auto& [id, glide] : m_glides) {
        Show(glide, glide.ease.Frame(now, glide.step));
        any = any || glide.ease.Moving();
    }
    if (!any) m_frames.revoke();
}

void WidthGlides::Show(Glide& glide, std::optional<double> width) noexcept {
    if (!width) return;
    xaml::FrameworkElement element = glide.element.get();
    if (!element) return;
    try {
        if (element.Width() == *width) return;  // already Apple's value
        m_writing = true;
        element.Width(*width);
    } catch (...) {
    }
    m_writing = false;
}

// Apple's last width back in place, and the callback gone.
void WidthGlides::Release(Glide& glide) noexcept {
    xaml::FrameworkElement element = glide.element.get();
    if (!element) return;
    try {
        element.UnregisterPropertyChangedCallback(xaml::FrameworkElement::WidthProperty(), glide.token);
        if (auto apple = glide.ease.Apple()) element.Width(*apple);
    } catch (...) {
    }
}

void WidthGlides::Sweep() noexcept {
    std::vector<theme::NodeId> gone;
    for (const auto& [id, glide] : m_glides) {
        if (!glide.element.get()) gone.push_back(id);
    }
    for (theme::NodeId id : gone) m_glides.erase(id);
    if (m_glides.empty()) m_frames.revoke();
}

}  // namespace ampify::win

#endif
