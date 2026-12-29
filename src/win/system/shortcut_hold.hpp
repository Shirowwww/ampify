#pragma once

// While a setting of the Ampify page listens for keys, the elements' global shortcuts are given back to Windows: their
// keys reach the page instead of firing. The page asks here, WinHost::Service follows on the thread that registered them.

#include <atomic>

namespace ampify::win {

inline std::atomic<bool> g_shortcutsHeld{false};

inline void HoldShortcuts(bool held) { g_shortcutsHeld.store(held); }
inline bool ShortcutsHeld() { return g_shortcutsHeld.load(); }

}  // namespace ampify::win
