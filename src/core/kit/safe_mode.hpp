#pragma once

#include <filesystem>
#include <string>

namespace ampify {

// Safe mode: if Apple Music keeps dying or hanging right after the kernel loads, the next
// launches start without any extension, so the user gets the untouched app back.
//
// The count lives in a small settings file. It goes up at every launch and goes back to zero
// once the app has proven healthy or closed normally (MarkHealthy), so a single bad update never
// locks the mods out, and neither do quick closes.
class SafeMode {
public:
    explicit SafeMode(std::filesystem::path statePath, int maxUnhealthyLaunches = 2);

    // Call once when the kernel starts. True when extensions must stay off for this launch. A state that cannot be read
    // or written is left as it is, since others keep their keys in it: that launch is not counted, and not safe.
    bool BeginLaunch();

    // Call once the app has been up and responsive for a while (8 seconds in the kernel), or once it closes normally.
    // False when the count could not be cleared.
    bool MarkHealthy();

    int UnhealthyLaunches() const;

    // BeginLaunch's answer for the next launch, without counting it. Not for the current one, which the count holds
    // until it is healthy: ThisLaunchSafe.
    bool IsActive() const;

    // Whether the app's current launch started in safe mode. Its count is cleared at once so the next launch tries
    // again: the library agent of this launch, and `ampify doctor`, read this instead.
    bool ThisLaunchSafe() const;

private:
    std::filesystem::path m_statePath;
    int m_maxUnhealthyLaunches;
};

}  // namespace ampify
