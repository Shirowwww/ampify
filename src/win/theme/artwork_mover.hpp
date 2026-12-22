#pragma once

// Plays what a theme's script asks of its artwork layers (core/theme/artwork_motion.hpp) on the grids that hold them.
// Each order is one set of compositor animations. A slow timer watches the player only while one plays: a pause or a
// seek sends the layers back to rest.

#if defined(AMPIFY_WITH_XAML)

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "../../core/theme/artwork_motion.hpp"
#include "../../core/theme/tree.hpp"
#include "../player/presence_watch.hpp"

namespace ampify::win {

// Interface thread only, one per window's backend.
class ArtworkMover {
public:
    ArtworkMover() = default;
    ~ArtworkMover();
    ArtworkMover(const ArtworkMover&) = delete;
    ArtworkMover& operator=(const ArtworkMover&) = delete;

    // Moves `layer`, a grid of Ampify's around the picture of the decor `id`, until Forget.
    void Attach(theme::NodeId id, const winrt::Microsoft::UI::Xaml::Controls::Grid& layer);
    void Forget(theme::NodeId id);

private:
    void Take();   // the newest order, unless the player stands still
    void Watch();  // the timer's tick
    void Play(const theme::ArtworkTimeline& frames);
    void Rest();
    void Still();

    std::map<theme::NodeId, winrt::Microsoft::UI::Xaml::Controls::Grid> m_layers;
    int m_listener = 0;
    std::uint64_t m_taken = 0;  // the serial of the last order looked at
    bool m_moved = false;       // an animation of ours may still hold the layers
    bool m_returning = false;   // they are on their way to rest, whatever the player does
    std::chrono::steady_clock::time_point m_until{};
    std::int64_t m_positionMs = 0;  // the player's at the last look
    std::int64_t m_lookedMs = 0;
    SeenTimer m_timer;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
