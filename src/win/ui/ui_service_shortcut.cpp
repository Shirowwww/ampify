// The button of a "shortcut" setting on the Ampify page: it shows the keys, listens after a click, and writes the next
// valid combination. Escape or a lost focus cancels, Delete or Backspace clears.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"
#include "../system/shortcut_hold.hpp"

#include <windows.h>  // GetKeyState; after the WinRT headers

#include "../../core/base/shortcut.hpp"

namespace ampify::win::ui_service_detail {

namespace {

using winrt::Windows::System::VirtualKey;

struct ShortcutCapture {
    std::string label;
    std::string value;  // as settings.txt holds it, empty for none
    bool listening = false;
    std::function<std::string(const std::string&)> takenBy;
    std::function<void(const std::string&)> write;
};

bool Down(int key) { return (GetKeyState(key) & 0x8000) != 0; }

bool IsModifier(VirtualKey key) {
    switch (static_cast<int>(key)) {
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
        case VK_MENU: case VK_LMENU: case VK_RMENU:
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
        case VK_LWIN: case VK_RWIN: return true;
        default: return false;
    }
}

void ShowText(const controls::Button& button, const ShortcutCapture& capture, const std::string& text) {
    button.Content(winrt::box_value(Wide(text)));
    automation::AutomationProperties::SetName(button, Wide(capture.label + ", " + text));
}

void ShowKeys(const controls::Button& button, const ShortcutCapture& capture) {
    ShowText(button, capture, capture.value.empty() ? i18n::Text("shortcut.none") : ShownShortcut(capture.value));
}

// The elements' own shortcuts are held while the button listens (shortcut_hold.hpp): pressing one here writes it.
void Listen(const controls::Button& button, ShortcutCapture& capture) {
    capture.listening = true;
    HoldShortcuts(true);
    ShowText(button, capture, i18n::Text("shortcut.press"));
}

void StopListening(const controls::Button& button, ShortcutCapture& capture) {
    if (!capture.listening) return;
    capture.listening = false;
    HoldShortcuts(false);
    ShowKeys(button, capture);
}

void Choose(const controls::Button& button, ShortcutCapture& capture, const std::string& keys) {
    const bool changed = keys != capture.value;
    capture.value = keys;
    StopListening(button, capture);
    if (changed) capture.write(keys);
}

// One key pressed while the button listens. False leaves it to the page: Tab moves on, and the lost focus cancels.
bool TakeKey(const controls::Button& button, ShortcutCapture& capture, VirtualKey key) {
    if (IsModifier(key)) return true;
    ShortcutKeys keys{Down(VK_CONTROL), Down(VK_MENU), Down(VK_SHIFT), Down(VK_LWIN) || Down(VK_RWIN),
                      static_cast<unsigned>(key)};
    if (key == VirtualKey::Tab && !keys.ctrl && !keys.alt && !keys.win) return false;
    if (!keys.ctrl && !keys.alt && !keys.shift && !keys.win) {
        if (key == VirtualKey::Escape) {
            StopListening(button, capture);
            return true;
        }
        if (key == VirtualKey::Delete || key == VirtualKey::Back) {
            Choose(button, capture, {});
            return true;
        }
        if (!KeyStandsAlone(keys.key)) {
            ShowText(button, capture, i18n::Text("shortcut.needsModifier"));
            return true;
        }
    }
    const std::string text = ShortcutText(keys);
    if (text.empty()) return true;  // a key no shortcut takes: it goes on listening
    if (const std::string owner = capture.takenBy(text); !owner.empty()) {
        ShowText(button, capture, i18n::Text("shortcut.taken", {{"name", owner}}));
        return true;
    }
    Choose(button, capture, text);
    return true;
}

}  // namespace

controls::Button ShortcutButton(UiService::Shared& shared, const std::string& label, const std::string& value,
                                std::function<std::string(const std::string&)> takenBy,
                                std::function<void(const std::string&)> write) {
    controls::Button button;
    if (shared.probe.button) button.Style(shared.probe.button);
    button.Width(kSettingControlWidth);
    auto capture = std::make_shared<ShortcutCapture>(ShortcutCapture{label, value, false, std::move(takenBy), std::move(write)});
    ShowKeys(button, *capture);
    button.Click([capture](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {
            if (!capture->listening) Listen(sender.as<controls::Button>(), *capture);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    // Before the button takes Space and Enter for a click, and the page the arrows. Handled ones too: Apple Music marks
    // Space so before the window's content sees it.
    xaml::Input::KeyEventHandler keys([capture](IInspectable const& sender, xaml::Input::KeyRoutedEventArgs const& args) noexcept {
        try {
            if (!capture->listening) return;
            // The Enter that started it may still be held.
            args.Handled(args.KeyStatus().WasKeyDown || TakeKey(sender.as<controls::Button>(), *capture, args.Key()));
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    button.AddHandler(xaml::UIElement::PreviewKeyDownEvent(), winrt::box_value(keys), true);
    auto cancel = [capture](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {
            StopListening(sender.as<controls::Button>(), *capture);
        } catch (...) {
            HoldShortcuts(false);
        }
    };
    button.LostFocus(cancel);
    button.Unloaded(cancel);  // the page left, or the card built again
    return button;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
