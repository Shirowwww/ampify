#if defined(AMPIFY_WITH_XAML)

#include "player_backdrop.hpp"

#include "../system/win_common.hpp"
#include "../xaml/tree_search.hpp"
#include "../xaml/winrt_abi.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../../core/base/journal.hpp"
#include "../../core/player/amp_abi.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Windowing.h>

#include <cstdint>
#include <memory>
#include <optional>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace windowing = winrt::Microsoft::UI::Windowing;

constexpr int kSearchLimit = 4000;  // elements walked to find the backdrop, as for the player's buttons

struct Backdrop {
    winrt::weak_ref<xaml::FrameworkElement> element;
    HWND window = nullptr;
    std::optional<bool> moves;  // what Ampify last asked; Apple starts it moving
};

rt::Ref LockupOf(const xaml::FrameworkElement& element) {
    rt::Ref lockup;
    const rt::Ref object(winrt::detach_abi(element.as<winrt::Windows::Foundation::IUnknown>()));
    rt::Query(object, rt::GuidOf(amp::kIidImmersionLockup), lockup);
    return lockup;
}

void Follow(Backdrop& backdrop) noexcept {
    try {
        const xaml::FrameworkElement element = backdrop.element.get();
        if (!element) return;
        const bool seen = WindowOnScreen(backdrop.window) && element.Opacity() > 0;
        if (backdrop.moves == seen) return;
        const HRESULT result = rt::CallSlot(LockupOf(element), amp::slot::kImmersionLockupPutAnimated,
                                            static_cast<std::uint8_t>(seen ? 1 : 0));
        if (SUCCEEDED(result)) backdrop.moves = seen;
    } catch (...) {
        // Called from Apple Music's own events: nothing may escape. The backdrop stays as it was.
    }
}

}  // namespace

void RestPlayerBackdrop(const xaml::Window& player, Journal& journal) noexcept {
    // Interface thread only. Never freed: releasing WinRT objects while the process exits can crash it.
    static auto* hooked = new winrt::weak_ref<xaml::FrameworkElement>();
    try {
        const auto root = player ? player.Content().try_as<xaml::UIElement>() : nullptr;
        if (!root) return;
        if (const auto known = hooked->get(); known && known.XamlRoot() == root.XamlRoot()) return;
        const xaml::FrameworkElement element = FindBreadthFirst(root, kSearchLimit, [](const xaml::FrameworkElement& each) {
            return winrt::get_class_name(each) == winrt::to_hstring(amp::kClassImmersionLockup);
        });
        if (!element) return;
        *hooked = winrt::make_weak(element);
        if (!LockupOf(element)) {
            journal.Write("Apple player: IImmersionLockup refused (another Apple Music version?), its background keeps moving");
            return;
        }
        auto backdrop = std::make_shared<Backdrop>();
        backdrop->element = *hooked;
        backdrop->window = WindowHandle(player);
        player.AppWindow().Changed([backdrop](auto const&, windowing::AppWindowChangedEventArgs const&) noexcept {
            Follow(*backdrop);
        });
        element.RegisterPropertyChangedCallback(xaml::UIElement::OpacityProperty(),
                                                [backdrop](auto const&, auto const&) noexcept { Follow(*backdrop); });
        Follow(*backdrop);
        journal.Write("Apple player: its moving background rests while it is not seen");
    } catch (const winrt::hresult_error& error) {
        journal.Write("Apple player: its moving background could not be followed (" + HresultText(error.code().value) + ")");
    } catch (...) {
        journal.Write("Apple player: its moving background could not be followed");
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
