// The button font of an Ampify dialog (dialog_fonts.hpp). Apple's template puts WebDings on its buttons.

#if defined(AMPIFY_WITH_XAML)

#include "dialog_fonts.hpp"
#include "../xaml/tree_search.hpp"
#include "../xaml/xaml_ending.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../../core/ui/apple_names.hpp"

#include <string_view>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace ampify::win {
namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;

// The dialog's template and its content are a few levels deep; the bound keeps a walk finite.
constexpr int kMaxDepth = 24;

// The template buttons of a ContentDialog: their font is always the text font.
bool IsTemplateButton(std::wstring_view name) {
    return name == L"PrimaryButton" || name == L"SecondaryButton" || name == L"CloseButton";
}

// A content button that sets its own font (a glyph written as text) keeps it: only the template's is replaced.
bool KeepsOwnFont(const controls::Button& button) {
    return HasLocalValue(button, controls::Control::FontFamilyProperty());
}

// Writes the font on the template buttons and on the content buttons that have none of their own, under `dialog`.
void GiveButtonsFont(const controls::ContentDialog& dialog, const media::FontFamily& font) {
    VisitDepthFirst(dialog, kMaxDepth - 1, [&](const xaml::DependencyObject& node) {
        if (auto button = node.try_as<controls::Button>()) {
            try {
                if (IsTemplateButton(button.Name()) || !KeepsOwnFont(button)) button.FontFamily(font);
            } catch (...) {
                // A button that is going away refuses the value: the next one still gets it.
            }
        }
        return TreeStep::Into;
    });
}

}  // namespace

void GiveDialogButtonsTextFont(const controls::ContentDialog& dialog) {
    // Later on the dispatcher: the buttons of new content exist in the visual tree only after a layout pass.
    auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
    if (!queue) return;
    // Low priority: the layout pass runs before it, so the new content's buttons are in the visual tree.
    TryEnqueueUi(queue, winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [dialog]() noexcept {
        try {
            // The text font is the one of the content, which is the dialog's body text.
            auto scroller = FindDepthFirstNamed(dialog, apple_ui::wide::kDialogScroller, kMaxDepth);
            auto content = scroller.try_as<controls::Control>();
            media::FontFamily font = content ? content.FontFamily() : dialog.FontFamily();
            GiveButtonsFont(dialog, font);
        } catch (...) {
            // The dialog is gone or still building: it keeps the template's font until the next call.
        }
    });
}

}  // namespace ampify::win

#endif
