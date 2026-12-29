#pragma once

// A keyboard shortcut as text, such as "Ctrl+Alt+Right": how settings.txt, the manifests and Ampify.keyboard write it.
// The one reader of these texts, for the scripts, the settings and the Windows host. Checked by tests/data/shortcuts.json.

#include <optional>
#include <string>
#include <string_view>

namespace ampify {

struct ShortcutKeys {
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool win = false;
    unsigned key = 0;  // Windows' virtual-key code
};

// The keys of a text written in any case and order ("control+right"). Nothing when it is not a shortcut, with why in
// `problem`: an unknown key or modifier, or a key alone other than a function or media key.
std::optional<ShortcutKeys> ReadShortcut(std::string_view text, std::string* problem = nullptr);

// The one way to write these keys ("Ctrl+Right"). Empty when a shortcut cannot use the key.
std::string ShortcutText(const ShortcutKeys& keys);

// Whether the key needs no modifier: function and media keys.
bool KeyStandsAlone(unsigned key);

// The keys as the person reads them on their keyboard, in the interface's language ("Strg+Alt+Rechts"). `text` is what
// ShortcutText wrote.
std::string ShownShortcut(std::string_view text);

}  // namespace ampify
