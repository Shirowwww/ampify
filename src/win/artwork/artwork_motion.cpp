// Built with AMPIFY_WITH_XAML, like the interface service that calls it.

#if defined(AMPIFY_WITH_XAML)

#include "artwork_motion.hpp"
#include "../xaml/xaml_ending.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.Threading.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "video_frames.hpp"
#include "video_rewind.hpp"
#include "../../core/ui/video_start.hpp"
#include "../system/win_common.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../xaml/tree_search.hpp"
#include "../../core/ui/apple_names.hpp"

namespace ampify::win {

namespace {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace dispatching = winrt::Microsoft::UI::Dispatching;
namespace media = winrt::Microsoft::UI::Xaml::Media;
namespace playback = winrt::Windows::Media::Playback;
namespace streams = winrt::Windows::Storage::Streams;
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace xamlimaging = winrt::Microsoft::UI::Xaml::Media::Imaging;

constexpr int kMiniSearchLimit = 400;     // the artwork sits near the top of the mini player's tree
constexpr int kWindowSearchLimit = 6000;  // elements walked in the main window or the full-screen player
constexpr double kShownOpacity = 0.99;    // Apple's cover behind the album view has faded in
// Over the video, under the album view's controls: how dark (of 255) at each height, from the window's top.
constexpr std::pair<double, std::uint8_t> kVeil[] = {{0.0, 0x66}, {0.3, 0x33}, {0.55, 0x66}, {1.0, 0xC0}};
constexpr auto kDownloadTimeout = std::chrono::seconds(20);
constexpr auto kDownloadAgain = std::chrono::seconds(30);  // after a download that failed (no network for a moment)...
constexpr int kDownloadAgainDoublings = 3;  // ...twice as long after each other failure, 4 minutes at most
constexpr std::uint32_t kMaxVideoBytes = 8u * 1024 * 1024;  // Apple's 486 px loop is under 2 MB
constexpr std::size_t kKeptVideos = 6;  // the albums played lately, so going back to one does not download it again

struct PlaceTraits {
    const wchar_t* element;  // the name of Ampify's player element
    const char* label;       // the place, in the log
};

PlaceTraits TraitsOf(MotionPlace place) {
    switch (place) {
        case MotionPlace::Playbar: return {L"AMPIFY_PlaybarMotion", "Play bar"};
        case MotionPlace::FullScreen: return {L"AMPIFY_FullScreenMotion", "Full-screen player"};
        case MotionPlace::Panel: return {L"AMPIFY_PanelMotion", "Panel"};
        case MotionPlace::Mini: break;
    }
    return {L"AMPIFY_MiniMotion", "Mini player"};
}

}  // namespace

// The mini player's album view: Apple hides the artwork there and draws the cover behind everything, blurred and
// darkened under its white controls. The video covers that drawing, so a veil of Ampify's darkens it instead.
struct MiniAlbumView {
    winrt::weak_ref<xaml::FrameworkElement> cover;  // Apple's drawing, at opacity 0 outside the album view
    winrt::weak_ref<controls::Panel> band;          // behind the controls: shows, fades and goes with them
    std::int64_t coverToken = 0;
    std::int64_t bandToken = 0;
    controls::Border veil{nullptr};
};

struct ArtworkMotionState : std::enable_shared_from_this<ArtworkMotionState> {
    MotionPlace place = MotionPlace::Mini;
    std::string address;  // what plays, or is being loaded
    std::uint64_t generation = 0;  // one more at each new address, so a late download is dropped
    bool loading = false;  // a download of this address is under way
    bool failed = false;   // this address could not be played: not tried again until another one comes...
    std::optional<std::chrono::steady_clock::time_point> againAt;  // ...or this moment, when only its download failed
    int downloadsFailed = 0;  // of this address, one after the other
    // Strong: Ampify's own elements, released on this thread. The canvas stands in the artwork's frame and asks no
    // room of it (a canvas measures 0): the image inside, sized to the canvas, then never makes Apple's frame grow.
    controls::Canvas element{nullptr};
    controls::Image image{nullptr};
    playback::MediaPlayer player{nullptr};
    std::shared_ptr<VideoFrames> frames;  // the player's frames, drawn into the image's source
    winrt::weak_ref<controls::Panel> frame;  // the artwork's frame it stands in
    MiniAlbumView album;  // Mini only
};

namespace {

// The videos downloaded, the most recent last. Any thread: the mini player gets a new thread at each opening, and the
// downloads end on the thread pool. Never destroyed: a static destructor would run after Windows shut COM down.
struct VideoCache {
    std::mutex lock;
    std::vector<std::pair<std::string, streams::IBuffer>> videos;
};
VideoCache& Cache() {
    static auto* cache = new VideoCache();
    return *cache;
}

streams::IBuffer Kept(const std::string& address) {
    VideoCache& cache = Cache();
    std::lock_guard<std::mutex> guard(cache.lock);
    for (const auto& [kept, buffer] : cache.videos) {
        if (kept == address) return buffer;
    }
    return nullptr;
}

void Keep(const std::string& address, const streams::IBuffer& buffer) {
    VideoCache& cache = Cache();
    std::lock_guard<std::mutex> guard(cache.lock);
    std::erase_if(cache.videos, [&](const auto& entry) { return entry.first == address; });
    cache.videos.emplace_back(address, buffer);
    if (cache.videos.size() > kKeptVideos) cache.videos.erase(cache.videos.begin());
}

bool Named(const xaml::FrameworkElement& element, std::wstring_view name) {
    return element.Name() == name;
}

// The frame inside Apple's ArtworkImage#ActualArtwork (its AspectRatioGrid), which Apple sizes and, in the mini
// player, grows into the album view; null while the window has not laid it out. The play bar's artwork is the one in
// HoverGrid#ThumbnailHoverGrid, the full-screen player's the one in its FullScreenPlayerView (its ImmersionLockup
// background has artwork too).
controls::Panel FindArtworkFrame(const xaml::DependencyObject& root, MotionPlace place) {
    if (place == MotionPlace::Panel) {
        auto frame = root.try_as<controls::Border>();
        return frame ? frame.Child().try_as<controls::Panel>() : nullptr;
    }
    xaml::DependencyObject scope = root;
    int limit = kMiniSearchLimit;
    if (place == MotionPlace::Playbar) {
        scope = FindBreadthFirst(root, kWindowSearchLimit, [](const auto& element) {
            return Named(element, apple_ui::wide::kSongDisplayArtwork);
        });
    } else if (place == MotionPlace::FullScreen) {
        scope = FindBreadthFirst(root, kWindowSearchLimit, [](const auto& element) {
            return std::wstring_view(winrt::get_class_name(element)).ends_with(apple_ui::wide::kFullScreenView);
        });
        limit = kWindowSearchLimit;
    }
    if (!scope) return nullptr;
    auto artwork = FindBreadthFirst(
        scope, limit, [](const auto& element) { return Named(element, apple_ui::wide::kArtwork); });
    if (!artwork) return nullptr;
    int count = xaml::Media::VisualTreeHelper::GetChildrenCount(artwork);
    for (int child = 0; child < count; child++) {
        if (auto panel = xaml::Media::VisualTreeHelper::GetChild(artwork, child).try_as<controls::Panel>()) return panel;
    }
    return nullptr;
}

// Apple's drawing of the cover while the album view is open, else null. Both parts change at each turn of the view: the
// band at its start when it closes, the cover once it has faded in when it opens.
xaml::FrameworkElement AlbumCover(const MiniAlbumView& album) {
    auto cover = album.cover.get();
    auto band = album.band.get();
    const bool open = cover && band && cover.Opacity() > kShownOpacity && band.Visibility() == xaml::Visibility::Visible;
    return open ? cover : nullptr;
}

void RemoveVeil(MiniAlbumView& album) noexcept {
    try {
        if (auto band = album.veil ? album.veil.Parent().try_as<controls::Panel>() : nullptr) {
            std::uint32_t index = 0;
            if (band.Children().IndexOf(album.veil, index)) band.Children().RemoveAt(index);
        }
    } catch (...) {
        // The window is going, the veil with it.
    }
    album.veil = nullptr;
}

// The band only covers the controls: the veil goes up to the window's top, where the caption buttons are white too.
void ShowVeil(MiniAlbumView& album) {
    auto band = album.band.get();
    if (!band) return;
    if (!album.veil) {
        media::LinearGradientBrush shade;
        shade.StartPoint({0, 0});
        shade.EndPoint({0, 1});
        for (const auto& [offset, alpha] : kVeil) {
            media::GradientStop stop;
            stop.Color(winrt::Windows::UI::Color{alpha, 0, 0, 0});
            stop.Offset(offset);
            shade.GradientStops().Append(stop);
        }
        album.veil = controls::Border();
        album.veil.Name(L"AMPIFY_MiniMotionVeil");
        album.veil.IsHitTestVisible(false);
        album.veil.Background(shade);
        band.Children().InsertAt(0, album.veil);
    }
    const xaml::Thickness margin{0, -static_cast<double>(band.ActualOffset().y), 0, 0};
    if (album.veil.Margin() != margin) album.veil.Margin(margin);
}

// The element leaves Apple's tree first, each step on its own: a player that fails to close never leaves a dead canvas
// over the cover.
void Remove(ArtworkMotionState& state) noexcept {
    RemoveVeil(state.album);
    try {
        if (state.element) {
            if (auto panel = state.element.Parent().try_as<controls::Panel>()) {
                std::uint32_t index = 0;
                if (panel.Children().IndexOf(state.element, index)) panel.Children().RemoveAt(index);
            }
        }
    } catch (...) {
    }
    if (state.frames) state.frames->Stop();
    state.frames = nullptr;
    try {
        if (state.player) {
            state.player.Pause();
            state.player.Source(nullptr);
            state.player.Close();
        }
    } catch (...) {
        // Already closed: it plays nothing more either way.
    }
    state.player = nullptr;
    state.element = nullptr;
    state.image = nullptr;
    state.frame = nullptr;
}

// A muted, looping player that stays out of Windows' media controls: the music's own session keeps them.
playback::MediaPlayer MakePlayer() {
    playback::MediaPlayer player;
    player.CommandManager().IsEnabled(false);
    player.IsMuted(true);
    player.IsLoopingEnabled(true);
    player.AutoPlay(true);
    RewindBeforeEnd(player);
    return player;
}

// An ordinary image, so the video turns, rounds and fades with the artwork (VideoFrames says why not a
// MediaPlayerElement), in a canvas that fills the frame.
void MakeElements(ArtworkMotionState& state) {
    state.element = controls::Canvas();
    state.element.Name(TraitsOf(state.place).element);
    state.element.IsHitTestVisible(false);  // the click on the artwork stays Apple's (the album view, the mini player)
    state.image = controls::Image();
    state.image.Stretch(xaml::Media::Stretch::UniformToFill);
    state.image.Opacity(0);  // until the first frame, so the still cover never blinks
    state.element.Children().Append(state.image);
}

// The image takes the canvas's size; the frames are copied at that size in pixels: small in the play bar, large in
// full screen.
void FitImage(const controls::Canvas& canvas, VideoFrames& frames) {
    auto image = canvas.Children().Size() > 0 ? canvas.Children().GetAt(0).try_as<controls::Image>() : nullptr;
    if (!image) return;
    image.Width(canvas.ActualWidth());
    image.Height(canvas.ActualHeight());
    double scale = canvas.XamlRoot() ? canvas.XamlRoot().RasterizationScale() : 1.0;
    frames.Side(static_cast<int>(std::max(canvas.ActualWidth(), canvas.ActualHeight()) * scale + 0.5));
}

// Makes the elements and the player, the frames going from one to the other.
void Make(ArtworkMotionState& state) {
    state.player = MakePlayer();
    MakeElements(state);
    xamlimaging::SoftwareBitmapSource source;
    state.image.Source(source);
    winrt::weak_ref<controls::Image> weakImage = winrt::make_weak(state.image);
    state.frames = VideoFrames::Start(state.player, source, dispatching::DispatcherQueue::GetForCurrentThread(),
                                      [weakImage, weak = state.weak_from_this()]() {
                                          if (auto image = weakImage.get()) image.Opacity(1);
                                          if (auto live = weak.lock(); live && AlbumCover(live->album)) ShowVeil(live->album);
                                      });
    std::weak_ptr<VideoFrames> weakFrames = state.frames;
    state.element.SizeChanged([weakFrames](const winrt::Windows::Foundation::IInspectable& sender, auto&&) noexcept {
        try {
            auto frames = weakFrames.lock();
            auto canvas = sender.try_as<controls::Canvas>();
            if (frames && canvas) FitImage(canvas, *frames);
        } catch (...) {
        }
    });
}

// Where the video goes among the frame's children: over Apple's pictures, under its rim (the Border that draws the
// artwork's edge, in the full-screen player), so the edge still shows. In the mini player's page, right over the cover.
std::uint32_t PlaceAmong(const controls::Panel& frame) {
    const auto children = frame.Children();
    for (std::uint32_t i = 0; i < children.Size(); i++) {
        auto child = children.GetAt(i).try_as<xaml::FrameworkElement>();
        if (child && Named(child, apple_ui::wide::kMiniAlbumCover)) return i + 1;
        if (children.GetAt(i).try_as<controls::Border>()) return i;
    }
    return children.Size();
}

// Puts the element in the artwork's frame, above Apple's still cover, when it is not there yet.
bool Place(ArtworkMotionState& state, const controls::Panel& frame) {
    if (!state.element) Make(state);
    if (state.frame.get() == frame && state.element.Parent() == frame) return true;
    if (auto old = state.element.Parent().try_as<controls::Panel>()) {
        std::uint32_t index = 0;
        if (old.Children().IndexOf(state.element, index)) old.Children().RemoveAt(index);
    }
    frame.Children().InsertAt(PlaceAmong(frame), state.element);
    state.frame = winrt::make_weak(frame);
    return true;
}

// The frame the video belongs in now, and the veil with it. The one found before is kept while Apple keeps it: the main
// window's tree is too large to walk at each refresh. False: not laid out yet.
bool Settle(ArtworkMotionState& state, const xaml::DependencyObject& root) {
    const xaml::FrameworkElement cover = AlbumCover(state.album);
    controls::Panel frame = state.frame.get();
    if (cover) {
        frame = media::VisualTreeHelper::GetParent(cover).try_as<controls::Panel>();
    } else if (!frame || !frame.IsLoaded() || !state.element || state.element.Parent() != frame || state.album.veil) {
        frame = root ? FindArtworkFrame(root, state.place) : nullptr;
    }
    if (!frame) return false;
    Place(state, frame);
    if (!cover) {
        RemoveVeil(state.album);
    } else if (state.image && state.image.Opacity() > 0) {  // until its first frame, Apple's own darkened cover shows
        ShowVeil(state.album);
    }
    return true;
}

void ForgetAlbumView(MiniAlbumView& album) noexcept {
    try {
        if (auto cover = album.cover.get()) {
            cover.UnregisterPropertyChangedCallback(xaml::UIElement::OpacityProperty(), album.coverToken);
        }
        if (auto band = album.band.get()) {
            band.UnregisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), album.bandToken);
        }
    } catch (...) {
        // The window is going: nothing calls back any more.
    }
    album.cover = nullptr;
    album.band = nullptr;
}

// The view turns between two refreshes of the window: the video changes place with it.
void WatchAlbumView(const std::shared_ptr<ArtworkMotionState>& state, const xaml::DependencyObject& root) {
    MiniAlbumView& album = state->album;
    if (!root || (album.cover.get() && album.band.get())) return;
    ForgetAlbumView(album);
    auto cover = FindBreadthFirst(root, kMiniSearchLimit, [](const auto& element) {
        return Named(element, apple_ui::wide::kMiniAlbumCover);
    });
    auto band = FindBreadthFirst<controls::Panel>(root, kMiniSearchLimit, [](const auto& element) {
        return Named(element, apple_ui::wide::kMiniAlbumBand);
    });
    if (!cover || !band) return;
    album.cover = winrt::make_weak(cover);
    album.band = winrt::make_weak(band);
    std::weak_ptr<ArtworkMotionState> weak = state;
    auto turned = [weak, weakRoot = winrt::make_weak(root)](auto&&, auto&&) noexcept {
        TryEnqueueUi(dispatching::DispatcherQueue::GetForCurrentThread(), [weak, weakRoot]() noexcept {
            try {
                auto live = weak.lock();
                if (live && live->element) Settle(*live, weakRoot.get());
            } catch (...) {
                // Work queued on Apple Music's thread: nothing may escape it.
            }
        });
    };
    album.coverToken = cover.RegisterPropertyChangedCallback(xaml::UIElement::OpacityProperty(), turned);
    album.bandToken = band.RegisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), turned);
}

// On the window's thread: this address is given up until another one comes, and the still cover shows again.
void Fail(ArtworkMotionState& state, const std::string& what, const std::string& why, Journal* journal) {
    state.loading = false;
    state.failed = true;
    Remove(state);
    if (journal) journal->Write(std::string(TraitsOf(state.place).label) + ": the animated cover could not be " + what +
                                " (" + why + ")");
}

// A video the system cannot decode (HEVC without its extension, say) never gives a frame: the player says so here, on
// one of its own threads.
void WatchFailure(const playback::MediaPlayer& player, const std::weak_ptr<ArtworkMotionState>& weak,
                  std::uint64_t generation, Journal* journal) {
    auto queue = dispatching::DispatcherQueue::GetForCurrentThread();
    player.MediaFailed([weak, generation, queue, journal](auto&&, const playback::MediaPlayerFailedEventArgs& args) noexcept {
        std::string why = "unreadable video";
        try {
            if (!args.ErrorMessage().empty()) why = winrt::to_string(args.ErrorMessage());
        } catch (...) {
        }
        TryEnqueueUi(queue, [weak, generation, why, journal]() noexcept {
            try {
                auto state = weak.lock();
                if (state && state->generation == generation && state->player) Fail(*state, "played", why, journal);
            } catch (...) {
                // Work queued on Apple Music's thread: nothing may escape it.
            }
        });
    });
}

// On the window's thread: the stream goes to the player if the same address is still wanted there.
void Deliver(const std::weak_ptr<ArtworkMotionState>& weak, std::uint64_t generation,
             const streams::InMemoryRandomAccessStream& stream, const std::string& failure, bool again,
             Journal* journal) {
    auto state = weak.lock();
    if (!state || state->generation != generation || !state->player) return;
    state->loading = false;
    if (!stream) {
        Fail(*state, "loaded", failure, journal);
        if (again) {
            const int doublings = std::min(state->downloadsFailed++, kDownloadAgainDoublings);
            state->againAt = std::chrono::steady_clock::now() + kDownloadAgain * (1 << doublings);
        }
        return;
    }
    WatchFailure(state->player, weak, generation, journal);
    state->player.Source(winrt::Windows::Media::Core::MediaSource::CreateFromStream(stream, L"video/mp4"));
    if (journal) journal->Write(std::string(TraitsOf(state->place).label) + ": animated cover given to the player over the artwork");
}

// Downloads the video (or takes it from the cache) and copies it into a stream on the thread pool, then delivers it on
// the window's thread.
winrt::fire_and_forget Load(std::string address, std::uint64_t generation, std::weak_ptr<ArtworkMotionState> weak,
                            dispatching::DispatcherQueue queue, Journal* journal) {
    streams::InMemoryRandomAccessStream stream{nullptr};
    std::string failure;
    bool again = false;
    try {
        co_await winrt::resume_background();
        streams::IBuffer buffer = Kept(address);
        if (!buffer) {
            winrt::Windows::Web::Http::HttpClient client;
            auto request = client.GetBufferAsync(winrt::Windows::Foundation::Uri(winrt::to_hstring(address)));
            auto timeout = winrt::Windows::System::Threading::ThreadPoolTimer::CreateTimer(
                [request](auto&&) {
                    try {
                        request.Cancel();
                    } catch (...) {
                    }
                },
                kDownloadTimeout);
            buffer = co_await request;
            timeout.Cancel();
            if (buffer && buffer.Length() > kMaxVideoBytes) {
                failure = "the video is larger than 8 MB";
                buffer = nullptr;
            }
            if (buffer) {
                StartVideoAtZero({buffer.data(), buffer.Length()});
                Keep(address, buffer);
            }
        }
        if (buffer) {
            stream = streams::InMemoryRandomAccessStream();
            co_await stream.WriteAsync(buffer);
            stream.Seek(0);
        } else if (failure.empty()) {
            failure = "no answer";
        }
    } catch (const winrt::hresult_error& error) {
        failure = HresultText(error.code().value);
        again = true;
        stream = nullptr;
    } catch (...) {
        failure = "unknown error";
        stream = nullptr;
    }
    TryEnqueueUi(queue, [weak, generation, stream, failure, again, journal]() noexcept {
        try {
            Deliver(weak, generation, stream, failure, again, journal);
        } catch (...) {
            // Work queued on Apple Music's thread: nothing may escape it.
        }
    });
}

// Once per process: this runs at each refresh of each window, all on the interface thread.
void SayStoppedByWindows(Journal& journal) {
    static bool said = false;
    if (said) return;
    said = true;
    journal.Write("Animated covers stay still: Windows' animation effects are off (Windows Settings > Accessibility > "
                  "Visual effects). The Animated cover extension has a setting to play them anyway");
}

}  // namespace

bool FollowArtworkMotion(std::shared_ptr<ArtworkMotionState>& state, MotionPlace place,
                         const xaml::DependencyObject& root, const std::string& address, bool always,
                         Journal& journal) noexcept {
    try {
        const bool stopped = !address.empty() && !always && !MotionAllowed();
        if (stopped) SayStoppedByWindows(journal);
        if (address.empty() || stopped) {
            if (state) ReleaseArtworkMotion(state);
            return true;
        }
        if (!state) {
            state = std::make_shared<ArtworkMotionState>();
            state->place = place;
        }
        if (address != state->address) {
            state->address = address;
            state->generation++;
            state->loading = false;
            state->failed = false;
            state->againAt.reset();
            state->downloadsFailed = 0;
            Remove(*state);  // the last album's video goes; the new one shows from its own first frame
        } else if (state->failed) {
            if (!state->againAt || std::chrono::steady_clock::now() < *state->againAt) return true;
            state->failed = false;
            state->againAt.reset();
        }
        if (place == MotionPlace::Mini) WatchAlbumView(state, root);
        if (!Settle(*state, root)) return false;  // not laid out yet: the next refresh looks again
        if (!state->loading && !state->player.Source()) {
            state->loading = true;
            Load(state->address, state->generation, state, dispatching::DispatcherQueue::GetForCurrentThread(), &journal);
        }
    } catch (const winrt::hresult_error& error) {
        journal.Write(std::string(TraitsOf(place).label) + ": the animated cover could not be shown (" +
                      HresultText(error.code().value) + ")");
        if (state) state->failed = true;
    } catch (...) {
        if (state) state->failed = true;
    }
    return true;
}

void ReleaseArtworkMotion(std::shared_ptr<ArtworkMotionState>& state) noexcept {
    if (!state) return;
    try {
        state->generation++;
        Remove(*state);
        ForgetAlbumView(state->album);
    } catch (...) {
        // The window is going: nothing is left to give back.
    }
    state.reset();
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
