// Apple's audio badge (the Lossless mark under the song in the play bar and in the mini player, and the flyout it
// opens) saying what an
// element asks (Ampify.ui.playbar.audioBadge): its words, its screen reader name and, after Apple's own Lossless mark,
// the element's icon. Apple's objects are changed in place and given back as they were: the words, the name, and the
// width of the mark's canvas, from which Ampify's icon is taken out again. Only while Apple shows its Lossless mark: a
// Dolby badge is left alone. Where the badge follows the artist (bottom-bar), the artist leaves the icon its room.
// Whatever elements ask, the flyout's line says the bits of a lossless song when Apple leaves them out ("ALAC 24
// bits/48 kHz" for "ALAC 48 kHz"): in Apple's own words, from the engine's reading of the stream.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include <cmath>

#include "../../core/player/now_playing.hpp"
#include "../../core/player/quality_line.hpp"
#include "../audio/audio_sharing.hpp"
#include "../xaml/xaml_ending.hpp"

#include <winrt/Windows.ApplicationModel.Resources.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

namespace ampify::win::ui_service_detail {

namespace {

namespace shapes = xaml::Shapes;

constexpr wchar_t kBadgeClass[] = L"AMP.UI.Views.AudioBadgeControl";
constexpr wchar_t kBadgeName[] = L"AudioBadgeControl";
constexpr wchar_t kButtonName[] = L"AudioBadgeButton";
constexpr wchar_t kLabelName[] = L"AudioBadgeLabel";
constexpr wchar_t kIconName[] = L"AMPIFY_AudioBadgeIcon";  // Ampify's path, beside Apple's in the mark's canvas
constexpr int kSearchLimit = 6000;  // elements walked in a window to find the badge
constexpr int kBadgeLimit = 200;    // the badge and its flyout hold a few dozen
constexpr wchar_t kAppleWords[] = L"ms-resource:///AMP.UI.Views/SharedResources/AudioBadging_";
constexpr std::chrono::milliseconds kLineEvery(500);  // the line, while the flyout is open: the song may change
// The element's paths, checked by ParseSvgIcon (path commands and numbers only), go in Data after "F1 ", the path
// language's nonzero fill, the one SVG uses.
constexpr wchar_t kPathOpen[] = L"<Path xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' Data='F1 ";

// One change made to Apple's badge or flyout, and what it held before.
struct Patch {
    enum class Kind { Text, Name, Icon, Room } kind = Kind::Text;
    // Text: a TextBlock; Name: the badge's button; Icon: Ampify's path; Room: what the artist's line scrolls
    xaml::DependencyObject target{nullptr};
    controls::Canvas canvas{nullptr};        // Icon: Apple's mark it was put in
    winrt::hstring apple;                    // Text, Name: Apple's words
    double appleWidth = 0;                   // Icon: the canvas's width before (NaN: sized by its layout)
    xaml::Thickness margin{};                // Room: Apple's margin
    std::int64_t token = 0;                  // Text, Name: the callback that keeps the words while Apple writes again
    bool inFlyout = false;                   // made in the flyout, which Apple may build again at each opening
};

// A callback on the visibility of one of Apple's marks: Lossless and Dolby take turns.
struct WatchedMark {
    winrt::weak_ref<controls::Canvas> mark;
    std::int64_t token = 0;
};

// The two forms of the flyout's line in Apple's language, empty when Apple Music has moved them.
struct LineForms {
    std::string plain;     // "ALAC %1$S kHz"
    std::string withBits;  // "ALAC %2$S bits/%1$S kHz"
};

}  // namespace

struct AudioBadgeState {
    UiAudioBadge wanted;
    winrt::weak_ref<xaml::FrameworkElement> control;  // Apple's AudioBadgeControl
    winrt::weak_ref<controls::Button> button;
    winrt::weak_ref<primitives::FlyoutBase> flyout;  // the one whose Opened Ampify listens to
    winrt::event_token opened{};
    std::vector<WatchedMark> watched;
    std::vector<Patch> patches;
    winrt::hstring appleWord;  // Apple's name of the badge ("Lossless"), to know its flyout
    LineForms forms;
    winrt::weak_ref<controls::TextBlock> line;  // the flyout's line Ampify completed
    winrt::hstring appleLine;                   // what Apple wrote there
    winrt::hstring ourLine;                     // what it says instead
    dispatching::DispatcherQueueTimer lineTimer{nullptr};  // runs while the flyout is open
    const char* refused = nullptr;  // why the icon was not drawn, for the log
    bool told = false;
};

namespace {

using Shared = UiService::Shared;

xaml::FrameworkElement FindBadge(const xaml::DependencyObject& root) {
    return FindBreadthFirst(root, kSearchLimit, [](const xaml::FrameworkElement& element) {
        return element.Name() == kBadgeName && winrt::get_class_name(element) == kBadgeClass;
    });
}

controls::Button FindButton(const xaml::DependencyObject& control) {
    return FindBreadthFirstNamed<controls::Button>(control, kButtonName, kBadgeLimit);
}

bool IsOurs(const xaml::UIElement& element) {
    auto path = element.try_as<shapes::Path>();
    return path && path.Name() == kIconName;
}

// Apple's path in one of its marks: a canvas without a name holding one path of Apple's (and Ampify's icon, once
// added). The Dolby marks are named (DolbyImageCompact). Null for any other canvas.
shapes::Path ApplePathOf(const controls::Canvas& canvas) {
    if (!canvas.Name().empty()) return nullptr;
    shapes::Path apple{nullptr};
    for (const xaml::UIElement& child : canvas.Children()) {
        if (IsOurs(child)) continue;
        auto path = child.try_as<shapes::Path>();
        if (!path || apple) return nullptr;  // another kind of child, or a second path of Apple's
        apple = path;
    }
    return apple;
}

std::vector<controls::Canvas> LosslessMarks(const xaml::DependencyObject& root) {
    std::vector<controls::Canvas> marks;
    VisitWhileQueueUnder(root, kBadgeLimit, [&](const xaml::DependencyObject& node) {
        auto canvas = node.try_as<controls::Canvas>();
        if (canvas && ApplePathOf(canvas)) marks.push_back(canvas);
        return TreeStep::Into;
    });
    return marks;
}

bool Shown(const controls::Canvas& mark) {
    return mark.Visibility() == xaml::Visibility::Visible;
}

// The element's SVG as one geometry of XAML, scaled to `height`, its paths filled as SVG fills them (nonzero). Null
// when it has none or the reader refuses it.
media::Geometry IconGeometry(const uirender::SvgIcon& svg, double height) {
    std::wstring text(kPathOpen);
    for (const std::string& data : svg.paths) {
        text += std::wstring(Wide(data));
        text += L' ';
    }
    text += L"'/>";
    shapes::Path path{nullptr};
    try {
        path = xaml::Markup::XamlReader::Load(winrt::hstring(text)).try_as<shapes::Path>();
    } catch (...) {
        return nullptr;
    }
    if (!path) return nullptr;
    media::Geometry geometry{path.Data()};
    path.Data(nullptr);  // a geometry belongs to one path
    media::ScaleTransform transform;
    transform.ScaleX(height / svg.height);
    transform.ScaleY(height / svg.height);
    geometry.Transform(transform);
    return geometry;
}

Patch* PatchOf(AudioBadgeState& state, const xaml::DependencyObject& target, Patch::Kind kind) {
    for (Patch& patch : state.patches) {
        if (patch.kind == kind && patch.target == target) return &patch;
    }
    return nullptr;
}

// Draws the element's icon right after Apple's mark, as tall as it and in its fill, so it takes the badge's colour;
// the canvas grows by the icon's width. Apple's own path is not touched.
void AddIcon(AudioBadgeState& state, const controls::Canvas& canvas, bool inFlyout) {
    for (const xaml::UIElement& child : canvas.Children()) {
        if (IsOurs(child)) return;  // in place already
    }
    uirender::SvgIcon svg = uirender::ParseSvgIcon(state.wanted.icon);
    double height = canvas.Height() > 0 ? canvas.Height() : canvas.ActualHeight();
    double appleWidth = std::isfinite(canvas.Width()) ? canvas.Width() : canvas.ActualWidth();
    media::Geometry geometry = svg.Usable() && svg.height > 0 && height > 0 ? IconGeometry(svg, height) : nullptr;
    if (!geometry) {
        state.refused = height > 0 ? "the icon could not be drawn" : "Apple's mark has no height yet";
        return;
    }
    double width = svg.width * height / svg.height;
    shapes::Path icon;
    icon.Name(kIconName);
    // Bound, not copied: Apple's fill turns light or dark with the window's mode.
    xaml::Data::Binding fill;
    fill.Source(ApplePathOf(canvas));
    fill.Path(xaml::PropertyPath(L"Fill"));
    icon.SetBinding(shapes::Shape::FillProperty(), fill);
    icon.Stretch(media::Stretch::None);
    icon.Width(width);
    icon.Height(height);
    icon.Data(geometry);
    controls::Canvas::SetLeft(icon, appleWidth);
    Patch patch;
    patch.kind = Patch::Kind::Icon;
    patch.target = icon;
    patch.canvas = canvas;
    patch.appleWidth = canvas.Width();
    patch.inFlyout = inFlyout;
    canvas.Children().Append(icon);
    canvas.Width(appleWidth + width);
    state.patches.push_back(std::move(patch));
}

void Restore(Patch& patch) {
    if (patch.kind == Patch::Kind::Icon) {
        std::uint32_t at = 0;
        if (patch.canvas.Children().IndexOf(patch.target.as<xaml::UIElement>(), at)) patch.canvas.Children().RemoveAt(at);
        patch.canvas.Width(patch.appleWidth);
        return;
    }
    if (patch.kind == Patch::Kind::Room) {
        patch.target.as<xaml::FrameworkElement>().Margin(patch.margin);
        return;
    }
    if (patch.kind == Patch::Kind::Text) {
        auto text = patch.target.as<controls::TextBlock>();
        text.UnregisterPropertyChangedCallback(controls::TextBlock::TextProperty(), patch.token);
        text.Text(patch.apple);
        return;
    }
    patch.target.UnregisterPropertyChangedCallback(automation::AutomationProperties::NameProperty(), patch.token);
    automation::AutomationProperties::SetName(patch.target, patch.apple);
}

// Gives back the patches `which` picks. They leave the list before any is restored: Apple can answer a restored word at
// once, and the Apply it calls then finds a list it may change.
template <typename Which>
void RestoreSome(AudioBadgeState& state, Which&& which) noexcept {
    std::vector<Patch> taken;
    auto keep = std::stable_partition(state.patches.begin(), state.patches.end(),
                                      [&](const Patch& patch) { return !which(patch); });
    std::move(keep, state.patches.end(), std::back_inserter(taken));
    state.patches.erase(keep, state.patches.end());
    for (Patch& patch : taken) {
        try {
            Restore(patch);
        } catch (...) {
            // Apple has torn the object down: nothing is left to give back.
        }
    }
}

void RestoreAll(AudioBadgeState& state) noexcept {
    RestoreSome(state, [](const Patch&) { return true; });
}

void Apply(const std::shared_ptr<AudioBadgeState>& state) noexcept;

// Words of Apple's (a text or a screen reader name) that say the element's label, and keep saying it when Apple
// writes them again with the next song: Apple's new words are kept to give back.
void PatchWords(const std::shared_ptr<AudioBadgeState>& state, const xaml::DependencyObject& target, Patch::Kind kind,
                bool inFlyout = false) {
    const winrt::hstring label = Wide(state->wanted.label);
    auto text = target.try_as<controls::TextBlock>();
    auto read = [&] { return kind == Patch::Kind::Text ? text.Text() : automation::AutomationProperties::GetName(target); };
    auto write = [&](const winrt::hstring& words) {
        if (kind == Patch::Kind::Text) text.Text(words);
        else automation::AutomationProperties::SetName(target, words);
    };
    if (Patch* patch = PatchOf(*state, target, kind)) {
        if (read() != label) {
            patch->apple = read();
            write(label);
        }
        return;
    }
    Patch patch;
    patch.kind = kind;
    patch.target = target;
    patch.apple = read();
    patch.inFlyout = inFlyout;
    auto property = kind == Patch::Kind::Text ? controls::TextBlock::TextProperty()
                                              : automation::AutomationProperties::NameProperty();
    std::weak_ptr<AudioBadgeState> weak = state;
    patch.token = target.RegisterPropertyChangedCallback(
        property, [weak](const xaml::DependencyObject&, const xaml::DependencyProperty&) noexcept {
            if (auto held = weak.lock()) Apply(held);
        });
    state->patches.push_back(std::move(patch));
    write(label);  // after the patch is kept: the callback it fires finds it and leaves the words alone
}

// The flyout of a Lossless badge: its title says the label, and the element's icon follows its large mark.
// Recognised by its title, Apple's name of the badge: the Dolby flyout keeps Apple's. What an earlier opening changed
// is given back first: Apple may have built the flyout again.
void PatchFlyout(const std::shared_ptr<AudioBadgeState>& state, const xaml::DependencyObject& content) {
    RestoreSome(*state, [](const Patch& patch) { return patch.inFlyout; });
    if (state->wanted.elementId.empty() || state->appleWord.empty()) return;
    bool lossless = false;
    VisitWhileQueueUnder(content, kBadgeLimit, [&](const xaml::DependencyObject& node) {
        auto text = node.try_as<controls::TextBlock>();
        if (text && text.Text() == state->appleWord) {
            PatchWords(state, text, Patch::Kind::Text, true);
            lossless = true;
        }
        return TreeStep::Into;
    });
    if (!lossless || state->wanted.icon.empty()) return;
    for (const controls::Canvas& mark : LosslessMarks(content)) {
        if (!Shown(mark)) continue;
        AddIcon(*state, mark, true);
        return;  // the large mark only, the flyout's first
    }
}

// Every element from the mark up to the badge shows: Apple keeps a compact mark and one with words, one collapsed.
bool ShownIn(const controls::Canvas& mark, const xaml::FrameworkElement& badge) {
    for (xaml::DependencyObject node = mark; node && node != badge; node = media::VisualTreeHelper::GetParent(node)) {
        auto element = node.try_as<xaml::UIElement>();
        if (element && element.Visibility() != xaml::Visibility::Visible) return false;
    }
    return true;
}

// What the artist's line holds, when a layout put the badge in that line. Null elsewhere.
xaml::FrameworkElement ArtistBeside(const xaml::FrameworkElement& badge) {
    auto line = media::VisualTreeHelper::GetParent(badge).try_as<controls::Panel>();
    if (!line) return nullptr;
    for (const xaml::UIElement& child : line.Children()) {
        auto artist = child.try_as<xaml::FrameworkElement>();
        if (!artist || artist.Name() != apple_ui::wide::kArtistTicker) continue;
        if (media::VisualTreeHelper::GetChildrenCount(artist) == 0) return nullptr;
        return media::VisualTreeHelper::GetChild(artist, 0).try_as<xaml::FrameworkElement>();
    }
    return nullptr;
}

// The layout keeps the width of Apple's mark after the artist: the icon beside it covered the artist's last letter.
void MakeRoom(AudioBadgeState& state, const xaml::FrameworkElement& badge) {
    double width = 0;
    for (const Patch& patch : state.patches) {
        if (patch.kind == Patch::Kind::Icon && !patch.inFlyout && ShownIn(patch.canvas, badge)) {
            width = patch.target.as<xaml::FrameworkElement>().Width();
        }
    }
    const xaml::FrameworkElement artist = width > 0 ? ArtistBeside(badge) : nullptr;
    RestoreSome(state, [&](const Patch& patch) { return patch.kind == Patch::Kind::Room && patch.target != artist; });
    if (!artist) return;
    if (!PatchOf(state, artist, Patch::Kind::Room)) {
        Patch patch;
        patch.kind = Patch::Kind::Room;
        patch.target = artist;
        patch.margin = artist.Margin();
        state.patches.push_back(std::move(patch));
    }
    xaml::Thickness margin = PatchOf(state, artist, Patch::Kind::Room)->margin;
    margin.Right += width;
    if (artist.Margin() != margin) artist.Margin(margin);
}

LineForms AppleLineForms() {
    using winrt::Windows::ApplicationModel::Resources::ResourceLoader;
    const auto words = [loader = ResourceLoader::GetForViewIndependentUse()](const wchar_t* name) {
        const winrt::Windows::Foundation::Uri address(winrt::hstring(std::wstring(kAppleWords) + name));
        return winrt::to_string(loader.GetStringForReference(address));
    };
    return {words(L"InputDetailsNoBitDepth"), words(L"InputDetails")};
}

// Completes the flyout's line with the bits of the song playing, or puts Apple's back when they are not known. The line
// may still say the last song's: Apple does not write it again when the next one has the same rate.
void SayBits(AudioBadgeState& state, const xaml::DependencyObject& content) {
    const int bits = SharedSongBits(CurrentNowPlaying().catalogId);
    const auto completed = [&](const winrt::hstring& apple, int with) {
        return QualityLineWithBits(winrt::to_string(apple), state.forms.plain, state.forms.withBits, with);
    };
    controls::TextBlock line{nullptr};
    winrt::hstring apple;
    VisitWhileQueueUnder(content, kBadgeLimit, [&](const xaml::DependencyObject& node) {
        auto text = line ? nullptr : node.try_as<controls::TextBlock>();
        if (!text) return TreeStep::Into;
        const winrt::hstring shown = text.Text();
        const winrt::hstring written = !state.ourLine.empty() && shown == state.ourLine ? state.appleLine : shown;
        constexpr int kAnyBits = 1;
        if (completed(written, kAnyBits)) {
            line = text;
            apple = written;
        }
        return TreeStep::Into;
    });
    if (!line) return;  // Dolby, AAC, or a line where Apple says the bits
    if (bits == 0) {
        if (audio::SharedAudio* block = SharedAudioBlock()) audio::DemandSound(*block, SharedAudioNowMs());
    }
    const std::optional<std::string> said = completed(apple, bits);
    const winrt::hstring wanted = said ? winrt::to_hstring(*said) : apple;
    state.line = winrt::make_weak(line);
    state.appleLine = apple;
    state.ourLine = wanted;
    if (line.Text() != wanted) line.Text(wanted);
}

void FollowLine(const std::shared_ptr<AudioBadgeState>& state, const controls::Flyout& flyout) {
    if (state->forms.withBits.empty()) return;
    SayBits(*state, flyout.Content());
    if (!state->lineTimer) {
        state->lineTimer = dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
        state->lineTimer.Interval(kLineEvery);
        std::weak_ptr<AudioBadgeState> weak = state;
        OnUiTick(state->lineTimer, [weak](auto const& timer, auto const&) noexcept {
            try {
                auto held = weak.lock();
                auto shown = held ? held->flyout.get().try_as<controls::Flyout>() : nullptr;
                if (shown && shown.IsOpen() && shown.Content()) SayBits(*held, shown.Content());
                else timer.Stop();
            } catch (...) {
                // Nothing may escape into Apple Music's XAML frame.
            }
        });
    }
    state->lineTimer.Start();
}

void GiveBackLine(AudioBadgeState& state) noexcept {
    try {
        if (state.lineTimer) state.lineTimer.Stop();
        if (auto line = state.line.get(); line && line.Text() == state.ourLine) line.Text(state.appleLine);
    } catch (...) {
        // Apple has torn the flyout down.
    }
    state.lineTimer = nullptr;
    state.line = nullptr;
    state.appleLine = state.ourLine = {};
}

void WatchFlyout(const std::shared_ptr<AudioBadgeState>& state, const controls::Button& button) {
    if (state->opened) return;
    auto flyout = button.Flyout();
    if (!flyout) return;  // looked for again at the next Apply
    std::weak_ptr<AudioBadgeState> weak = state;
    state->opened = flyout.Opened([weak](const IInspectable& sender, const IInspectable&) noexcept {
        try {
            auto held = weak.lock();
            auto shown = sender.try_as<controls::Flyout>();
            if (!held || !shown || !shown.Content()) return;
            PatchFlyout(held, shown.Content());
            FollowLine(held, shown);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    state->flyout = winrt::make_weak(flyout);
}

// Puts the wanted badge in place, or Apple's back: called on each change of the request and each time Apple writes
// the badge again (its words, or which of its marks shows).
void Apply(const std::shared_ptr<AudioBadgeState>& state) noexcept {
    try {
        auto control = state->control.get();
        auto button = state->button.get();
        if (!control || !button) return;
        std::vector<controls::Canvas> marks = LosslessMarks(control);
        bool lossless = std::any_of(marks.begin(), marks.end(), Shown);
        WatchFlyout(state, button);
        if (state->wanted.elementId.empty() || !lossless) {
            RestoreAll(*state);
            return;
        }
        PatchWords(state, button, Patch::Kind::Name);
        // Apple may show its Lossless mark before it writes the word: until then the button still says Dolby Atmos.
        if (Patch* name = PatchOf(*state, button, Patch::Kind::Name)) state->appleWord = name->apple;
        VisitWhileQueueUnder(control, kBadgeLimit, [&](const xaml::DependencyObject& node) {
            auto text = node.try_as<controls::TextBlock>();
            if (text && text.Name() == kLabelName) PatchWords(state, text, Patch::Kind::Text);
            return TreeStep::Into;
        });
        // The flyout's words too, when Apple writes them again while it is open.
        std::vector<xaml::DependencyObject> flyoutTexts;
        for (const Patch& patch : state->patches) {
            if (patch.inFlyout && patch.kind == Patch::Kind::Text) flyoutTexts.push_back(patch.target);
        }
        for (const auto& text : flyoutTexts) PatchWords(state, text, Patch::Kind::Text, true);
        if (!state->wanted.icon.empty()) {
            for (const controls::Canvas& mark : marks) AddIcon(*state, mark, false);
        }
        MakeRoom(*state, control);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

void Unwatch(AudioBadgeState& state) noexcept {
    GiveBackLine(state);
    try {
        if (auto flyout = state.flyout.get(); flyout && state.opened) flyout.Opened(state.opened);
    } catch (...) {
        // Apple has torn the flyout down.
    }
    for (const WatchedMark& watched : state.watched) {
        try {
            if (auto mark = watched.mark.get()) {
                mark.UnregisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), watched.token);
            }
        } catch (...) {
            // Apple has torn the mark down.
        }
    }
    state.opened = {};
    state.flyout = nullptr;
    state.watched.clear();
}

// Finds Apple's badge and its button, and listens to its marks. False, with nothing kept, until both are there.
bool Attach(const std::shared_ptr<AudioBadgeState>& state, const xaml::DependencyObject& root) {
    xaml::FrameworkElement control = root ? FindBadge(root) : nullptr;
    controls::Button button = control ? FindButton(control) : nullptr;
    if (!button) return false;
    state->control = winrt::make_weak(control);
    state->button = winrt::make_weak(button);
    std::weak_ptr<AudioBadgeState> weak = state;
    for (const controls::Canvas& mark : LosslessMarks(control)) {
        std::int64_t token = mark.RegisterPropertyChangedCallback(
            xaml::UIElement::VisibilityProperty(), [weak](const xaml::DependencyObject&, const xaml::DependencyProperty&) noexcept {
                if (auto held = weak.lock()) Apply(held);
            });
        state->watched.push_back(WatchedMark{winrt::make_weak(mark), token});
    }
    return true;
}

}  // namespace

void FollowAudioBadge(Shared& shared, const std::shared_ptr<WindowContext>& context) {
    // The play bar's badge, and the one under the song in the mini player, on that window's own thread.
    if (context->role != WindowRole::Main && context->role != WindowRole::Mini) return;
    const std::string where = context->role == WindowRole::Mini ? "the mini player's" : "the play bar's";
    UiAudioBadge wanted;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        wanted = shared.audioBadge;
    }
    if (!context->audioBadge) {
        context->audioBadge = std::make_shared<AudioBadgeState>();
        try {
            context->audioBadge->forms = AppleLineForms();
        } catch (const winrt::hresult_error&) {
            // Said below, as for forms Apple renamed: its flyout keeps its own line.
        }
        if (context->audioBadge->forms.withBits.empty()) {
            shared.Once("badge-line", "Interface: Apple's words for a song's bits were not found, the badge's flyout keeps its line");
        }
    }
    auto state = context->audioBadge;
    bool changed = wanted.label != state->wanted.label || wanted.icon != state->wanted.icon ||
                   wanted.elementId != state->wanted.elementId;
    if (changed) RestoreAll(*state);  // a new icon or label starts again from Apple's badge
    state->wanted = wanted;
    auto control = state->control.get();
    if (!control || !control.IsLoaded() || !state->button.get()) {
        Unwatch(*state);
        RestoreAll(*state);
        state->control = nullptr;
        state->button = nullptr;
        if (!Attach(state, context->root.get())) {
            if (!wanted.elementId.empty()) shared.Once("badge-missing|" + where, "Interface: " + where + " audio badge was not found");
            return;
        }
    }
    Apply(state);
    if (state->refused) {
        shared.Once("badge-icon|" + where,
                    "Interface: " + where + " audio badge's icon was not drawn: " + std::string(state->refused));
        state->refused = nullptr;
    }
    if (!wanted.elementId.empty() && !state->told) {
        shared.journal.Write("Interface: " + where + " audio badge says \"" + wanted.label + "\" for " + wanted.elementId);
        state->told = true;
    }
}

void ReleaseAudioBadge(WindowContext& context) noexcept {
    if (!context.audioBadge) return;
    Unwatch(*context.audioBadge);
    RestoreAll(*context.audioBadge);
    context.audioBadge.reset();
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
