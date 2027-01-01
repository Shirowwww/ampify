// The panel of a release's changes (core/kit/release_screen.hpp): the release shown as an album, its cover moving on the
// left and its highlights listed as tracks on the right, one open at a time and each with its own picture on the cover.
// The list of every change is one click away. A release without highlights shows that list beside its cover.

#if defined(AMPIFY_WITH_XAML)

#include "whats_new_pictures.hpp"
#include "wide_dialog.hpp"

#include <cmath>
#include <numbers>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/base/locale_format.hpp"
#include "../../core/base/text_util.hpp"
#include "../../core/kit/kit_layout.hpp"
#include "../../core/kit/release_screen.hpp"
#include "../../core/kit/whats_new.hpp"
#include "../../core/ui/topbar.hpp"
#include "../artwork/fluid_background.hpp"
#include "../theme/dialog_fonts.hpp"
#include "../xaml/xaml_ending.hpp"
#include "release_facts.hpp"
#include "release_notes.hpp"
#include "ui_renderer_detail.hpp"

namespace ampify::win::ui_service_detail {

namespace {

namespace comp = winrt::Microsoft::UI::Composition;
namespace animation = media::Animation;
namespace documents = winrt::Microsoft::UI::Xaml::Documents;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;

constexpr double kHeight = 540, kCoverWidth = 372;
constexpr std::size_t kFewTracks = 5;  // more stand closer together, in a taller panel
constexpr double kTallHeight = 600;
constexpr double kAloneWidth = 540;  // without the cover, in a narrow window
constexpr double kNarrow = 780;
constexpr double kVersionSize = 84;
constexpr auto kStay = std::chrono::seconds(7);  // a highlight on screen before the next one
constexpr double kDimmed = 0.58;                 // of the cover under a picture
constexpr char kPreviewFile[] = "whats_new.json";  // in the Ampify folder: tried there before it is built in

struct Track {
    controls::Button head{nullptr};
    xaml::FrameworkElement whole{nullptr}, number{nullptr}, bars{nullptr}, more{nullptr};
    media::ScaleTransform progress{nullptr};
};

// Everything the handlers need. The dialog's Closed handler holds it and empties it, which ends the cycle.
struct WhatsNew {
    ReleaseScreen screen;
    std::vector<Track> tracks;
    std::size_t open = 0;
    bool showsAll = false;
    bool pointerInside = false, keyboardInside = false;  // someone reads: the open track stays
    controls::Grid root{nullptr}, cover{nullptr}, picture{nullptr};
    controls::Border shade{nullptr};
    controls::TextBlock version{nullptr};
    controls::ScrollViewer list{nullptr}, all{nullptr};
    controls::Button allButton{nullptr};
    animation::Storyboard run{nullptr};
    dispatching::DispatcherQueueTimer moving{nullptr};  // of the picture shown
    std::unique_ptr<FluidBackgrounds> fluids;
    xaml::FrameworkElement fluid{nullptr};
};
using State = std::shared_ptr<WhatsNew>;

// A steady beat for the cover, which moves without any music playing.
FluidMusic CoverMusic() {
    constexpr std::int64_t kBeatMs = 1500;
    FluidMusic music;
    music.playing = true;
    music.nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count();
    music.hit.count = static_cast<std::uint32_t>(music.nowMs / kBeatMs);
    music.hit.atMs = music.nowMs / kBeatMs * kBeatMs;
    music.hit.force = 0.7f;
    return music;
}

theme::FluidLook CoverLook() {
    theme::FluidLook look;
    look.style = theme::FluidStyle::Contour;
    look.colours = {0x3b0f3f, 0xc2183f, 0xff2f56, 0xff7a4d, 0xffd2ae};
    return look;
}

// The big number of the release makes room for a picture, and comes back with the cover alone.
void ShowPicture(const State& state, const ReleaseScene& scene) {
    constexpr float kSmall = 0.4f;
    if (state->moving) state->moving.Stop();
    state->moving = nullptr;
    state->picture.Children().Clear();
    xaml::FrameworkElement picture = HighlightPicture(scene, state->moving);
    motion::FadeTo(state->shade, picture ? kDimmed : 0, std::chrono::milliseconds(350));
    const float size = picture ? kSmall : 1.0f;
    state->version.Scale(float3{size, size, 1});
    if (!picture) return;
    state->picture.Children().Append(picture);
    motion::Enter(state->picture, 14, std::chrono::milliseconds(350));
}

// --- the tracks ---

void OpenTrack(const State& state, std::size_t index);

void HoldOrRun(const WhatsNew& state) {
    if (!state.run) return;
    state.showsAll || state.pointerInside || state.keyboardInside ? state.run.Pause() : state.run.Resume();
}

// The line under the open track fills while it stays, then opens the next one. Without animations nothing moves on by
// itself.
void RunTrack(const State& state, const Track& track) {
    if (state->run) state->run.Stop();
    state->run = nullptr;
    if (!MotionAllowed() || state->tracks.size() < 2 || !track.progress) return;
    animation::DoubleAnimation fill;
    fill.From(0.0);
    fill.To(1.0);
    fill.Duration(xaml::DurationHelper::FromTimeSpan(kStay));
    animation::Storyboard::SetTarget(fill, track.progress);
    animation::Storyboard::SetTargetProperty(fill, L"ScaleX");
    animation::Storyboard run;
    run.Children().Append(fill);
    run.Completed([weak = std::weak_ptr(state)](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto live = weak.lock(); live && !live->tracks.empty()) OpenTrack(live, (live->open + 1) % live->tracks.size());
        });
    });
    state->run = run;
    run.Begin();
    HoldOrRun(*state);
}

void OpenTrack(const State& state, std::size_t index) {
    if (index >= state->tracks.size()) return;
    state->open = index;
    for (std::size_t at = 0; at < state->tracks.size(); at++) {
        const Track& track = state->tracks[at];
        const bool open = at == index;
        track.more.Visibility(open ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        track.bars.Visibility(open ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        track.number.Opacity(open ? 0 : 1);
        automation::AutomationProperties::SetItemStatus(track.head, open ? Wide(state->screen.highlights[at].text) : L"");
        if (track.progress) track.progress.ScaleX(0);
    }
    if (state->list) {  // a long list in a low window scrolls to the track it opens
        state->list.UpdateLayout();
        state->tracks[index].whole.StartBringIntoView();
    }
    motion::Enter(state->tracks[index].more, 6, std::chrono::milliseconds(300));
    ShowPicture(state, state->screen.highlights[index].scene);
    RunTrack(state, state->tracks[index]);
}

// Three bars that rise and fall, as beside the song playing.
controls::StackPanel PlayingBars() {
    constexpr std::array<int, 3> kPaces{900, 620, 780};
    constexpr double kBarHeight = 13;
    controls::StackPanel bars;
    bars.Orientation(controls::Orientation::Horizontal);
    bars.Spacing(2);
    bars.VerticalAlignment(xaml::VerticalAlignment::Center);
    for (int pace : kPaces) {
        auto bar = LoadXaml<controls::Border>(L"<Border " + std::wstring(kXmlns) +
                                              L" Width='3' CornerRadius='1' Background='{ThemeResource AccentTextFillColorPrimaryBrush}'/>");
        if (!bar) continue;
        bar.Height(kBarHeight);
        bars.Children().Append(bar);
        if (!MotionAllowed()) continue;
        comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(bar);
        visual.CenterPoint(float3{0, static_cast<float>(kBarHeight), 0});
        comp::ScalarKeyFrameAnimation dance = visual.Compositor().CreateScalarKeyFrameAnimation();
        dance.InsertKeyFrame(0, 0.25f);
        dance.InsertKeyFrame(1, 1);
        dance.Duration(std::chrono::milliseconds(pace));
        dance.Direction(comp::AnimationDirection::Alternate);
        dance.IterationBehavior(comp::AnimationIterationBehavior::Forever);
        visual.StartAnimation(L"Scale.Y", dance);
    }
    return bars;
}

// Closes the panel and goes to the Marketplace or to Ampify's settings, as their buttons do.
void GoTo(UiModel& model, const UiEventSink& sink, ReleaseTarget target) {
    if (target == ReleaseTarget::Settings) {
        model.Navigate(kAmpifyPageOwner, kAmpifyPagePath);
        return;
    }
    model.Navigate(kMarketplaceId, "/marketplace");
    if (sink) sink(UiEvent{kMarketplaceId, 0, false, "/marketplace", dispatch::kPageShow});
}

controls::StackPanel BuildTrack(UiService::Shared& shared, const State& state, const controls::ContentDialog& dialog,
                                std::size_t index) {
    constexpr double kIndent = 34;
    const ReleaseHighlight& highlight = state->screen.highlights[index];
    Track track;
    track.head = QuietButton("");
    track.head.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    track.head.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    const double above = state->screen.highlights.size() > kFewTracks ? 8 : 14;
    track.head.Padding(xaml::Thickness{8, above, 8, above});
    Name(track.head, "AMPIFY_WhatsNewTrack" + std::to_string(index + 1), highlight.title);
    controls::Grid line = TwoColumns(kIndent - 8);
    track.number = PanelText(std::to_string(index + 1), 15, 400, true);
    track.number.VerticalAlignment(xaml::VerticalAlignment::Center);
    track.bars = PlayingBars();
    controls::TextBlock title = PanelText(highlight.title, 16, 600, false);
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(title, 1);
    line.Children().Append(track.number);
    line.Children().Append(track.bars);
    line.Children().Append(title);
    track.head.Content(line);
    track.head.Click([weak = std::weak_ptr(state), index](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto live = weak.lock()) OpenTrack(live, index);
        });
    });

    controls::StackPanel more;
    more.Margin(xaml::Thickness{kIndent, 4, 12, 16});  // clear of the frame the keyboard draws around the head
    more.Spacing(8);
    more.Children().Append(PanelText(highlight.text, 14, 400, true));
    if (highlight.opens != ReleaseTarget::None) {
        controls::HyperlinkButton open;
        open.FontFamily(TextFont());
        open.Padding(xaml::Thickness{0, 4, 0, 4});
        const char* key = highlight.opens == ReleaseTarget::Settings ? "whatsNew.toSettings" : "mods.openMarketplace";
        open.Content(winrt::box_value(Wide(i18n::Text(key))));
        Name(open, "AMPIFY_WhatsNewOpen" + std::to_string(index + 1), i18n::Text(key));
        open.Click([dialog = winrt::make_weak(dialog), model = &shared.model, sink = &shared.sink,
                    target = highlight.opens](auto&&, auto&&) noexcept {
            Guarded([&] {
                if (auto shown = dialog.get()) shown.Hide();
                GoTo(*model, *sink, target);
            });
        });
        more.Children().Append(open);
    }
    if (auto groove = LoadXaml<controls::Grid>(
            L"<Grid " + std::wstring(kXmlns) + L" Height='2' CornerRadius='1' Background='{ThemeResource "
            L"DividerStrokeColorDefaultBrush}'><Border Background='{ThemeResource AccentTextFillColorPrimaryBrush}'>"
            L"<Border.RenderTransform><ScaleTransform ScaleX='0'/></Border.RenderTransform></Border></Grid>")) {
        track.progress = groove.Children().GetAt(0).RenderTransform().try_as<media::ScaleTransform>();
        more.Children().Append(groove);
    }
    track.more = more;
    controls::StackPanel whole;
    whole.Children().Append(track.head);
    whole.Children().Append(more);
    track.whole = whole;
    state->tracks.push_back(std::move(track));
    return whole;
}

controls::ScrollViewer Scrolling(const xaml::UIElement& content) {
    controls::ScrollViewer scroller;
    scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
    scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    scroller.Content(content);
    controls::Grid::SetRow(scroller, 1);
    return scroller;
}

// --- every change ---

constexpr double kItemIndent = 18;

// Text whose `code` is in a fixed-width font.
controls::TextBlock CodeText(const std::string& text, double size, std::uint16_t weight, bool dim) {
    controls::TextBlock block = PanelText("", size, weight, dim);
    bool code = false;
    for (std::size_t from = 0; from <= text.size(); code = !code) {
        const std::size_t mark = std::min(text.find('`', from), text.size());
        documents::Run run;
        run.Text(winrt::hstring(Wide(text.substr(from, mark - from))));
        if (code) {
            run.FontFamily(media::FontFamily(L"Cascadia Mono, Consolas"));
            run.FontSize(size - 1);
        }
        block.Inlines().Append(run);
        from = mark + 1;
    }
    return block;
}

// A release's number, and its day in the reader's language.
xaml::FrameworkElement ReleaseHeading(const NoteBlock& block) {
    controls::StackPanel line;
    line.Orientation(controls::Orientation::Horizontal);
    line.Spacing(10);
    controls::TextBlock version = PanelText(block.lead, 22, 700, false);
    automation::AutomationProperties::SetHeadingLevel(version, automation::Peers::AutomationHeadingLevel::Level2);
    line.Children().Append(version);
    int year = 0, month = 0, day = 0;
    if (sscanf_s(block.rest.c_str(), "%d-%d-%d", &year, &month, &day) == 3) {
        controls::TextBlock date = PanelText(i18n::DateText(i18n::Language(), year, month, day), 13, 400, true);
        date.VerticalAlignment(xaml::VerticalAlignment::Bottom);
        date.Margin(xaml::Thickness{0, 0, 0, 4});
        line.Children().Append(date);
    }
    return line;
}

// A change: what it is, then its details under it, beside a dot of the accent.
xaml::FrameworkElement ChangeRow(const NoteBlock& block) {
    controls::Grid row = TwoColumns(kItemIndent);
    if (auto dot = LoadXaml<controls::Border>(
            L"<Border " + std::wstring(kXmlns) + L" Width='5' Height='5' CornerRadius='2.5' HorizontalAlignment='Left' "
            L"VerticalAlignment='Top' Margin='0,8,0,0' Background='{ThemeResource AccentTextFillColorPrimaryBrush}'/>")) {
        row.Children().Append(dot);
    }
    controls::StackPanel words;
    words.Spacing(2);
    words.Children().Append(CodeText(block.lead, 14, 600, false));
    if (!block.rest.empty()) words.Children().Append(CodeText(block.rest, 13, 400, true));
    controls::Grid::SetColumn(words, 1);
    row.Children().Append(words);
    return row;
}

controls::ScrollViewer BuildAllChanges(std::string_view notes) {
    controls::StackPanel column;
    column.Padding(xaml::Thickness{8, 0, 20, 12});
    const NoteBlock* above = nullptr;
    const std::vector<NoteBlock> blocks = ParseReleaseNotes(notes);
    for (const NoteBlock& block : blocks) {
        using Kind = NoteBlock::Kind;
        xaml::FrameworkElement element{nullptr};
        double space = 14;
        if (block.kind == Kind::Release) {
            element = ReleaseHeading(block);
            space = 20;
            if (above) {
                xaml::FrameworkElement line = MakeDivider();
                line.Margin(xaml::Thickness{0, 24, 0, 0});
                column.Children().Append(line);
            }
        } else if (block.kind == Kind::Heading) {
            controls::TextBlock heading = PanelText(block.text, 17, 700, false);
            automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level3);
            element = heading;
            space = 24;
        } else if (block.kind == Kind::Paragraph) {
            element = PanelText(block.text, 15, 400, false);
            space = 6;
        } else {
            element = ChangeRow(block);
            if (above && above->kind == Kind::Paragraph) space = 18;
            if (above && above->kind == Kind::Heading) space = 10;
        }
        if (above) element.Margin(xaml::Thickness{0, space, 0, 0});
        column.Children().Append(element);
        above = &block;
    }
    controls::ScrollViewer scroller = Scrolling(column);
    scroller.Visibility(xaml::Visibility::Collapsed);
    return scroller;
}

void ShowAll(const State& state, bool all) {
    state->showsAll = all;
    state->list.Visibility(all ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    state->all.Visibility(all ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    const std::string label = i18n::Text(all ? "whatsNew.back" : "whatsNew.all");
    state->allButton.Content(winrt::box_value(Wide(label)));
    automation::AutomationProperties::SetName(state->allButton, Wide(label));
    motion::Enter(all ? state->all : state->list);
    HoldOrRun(*state);
}

// --- the panel ---

controls::Grid BuildCover(const State& state) {
    controls::Grid cover;
    cover.Background(Solid(0x3a2230));  // until the fluid is drawn, and on a PC that cannot
    cover.CornerRadius(xaml::CornerRadius{8, 0, 0, 8});
    automation::AutomationProperties::SetAccessibilityView(cover, automation::Peers::AccessibilityView::Raw);
    state->fluids = std::make_unique<FluidBackgrounds>(CoverMusic);
    state->fluid = state->fluids->Make(L"AMPIFY_WhatsNewCover", CoverLook(), [] { return theme::FluidPalette(); });
    if (state->fluid) cover.Children().Append(state->fluid);
    state->shade = controls::Border();
    state->shade.Background(Solid(0x000000));
    state->shade.Opacity(0);
    cover.Children().Append(state->shade);
    if (auto foot = LoadXaml<controls::Border>(
            L"<Border " + std::wstring(kXmlns) + L" Height='240' VerticalAlignment='Bottom'><Border.Background><LinearGradientBrush "
            L"StartPoint='0,0' EndPoint='0,1'><GradientStop Color='#00000000'/><GradientStop Color='#99000000' Offset='1'/>"
            L"</LinearGradientBrush></Border.Background></Border>")) {
        cover.Children().Append(foot);
    }
    state->picture = controls::Grid();
    cover.Children().Append(state->picture);
    state->version = CoverText(state->screen.version, kVersionSize, 700);
    state->version.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    state->version.VerticalAlignment(xaml::VerticalAlignment::Bottom);
    state->version.Margin(xaml::Thickness{26, 0, 0, 28});
    state->version.CharacterSpacing(-40);
    state->version.SizeChanged([](IInspectable const& sender, xaml::SizeChangedEventArgs const& change) noexcept {
        Guarded([&] {  // it shrinks towards the corner it stands in
            sender.as<xaml::UIElement>().CenterPoint(float3{0, change.NewSize().Height, 0});
        });
    });
    if (MotionAllowed()) {
        xaml::Vector3Transition shrink;
        shrink.Duration(std::chrono::milliseconds(500));
        state->version.ScaleTransition(shrink);
    }
    cover.Children().Append(state->version);
    return cover;
}

controls::Grid BuildFoot(const State& state, const controls::ContentDialog& dialog) {
    controls::Grid foot;
    foot.Margin(xaml::Thickness{0, 12, 8, 0});
    controls::Grid::SetRow(foot, 2);
    state->allButton = QuietButton(i18n::Text("whatsNew.all"));
    Name(state->allButton, "AMPIFY_WhatsNewAll", i18n::Text("whatsNew.all"));
    state->allButton.Click([weak = std::weak_ptr(state)](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto live = weak.lock()) ShowAll(live, !live->showsAll);
        });
    });
    if (!kReleaseNotes.empty()) foot.Children().Append(state->allButton);
    controls::Button go;
    MakeAccentButton(go);
    go.FontFamily(TextFont());
    go.Content(winrt::box_value(Wide(i18n::Text("whatsNew.go"))));
    go.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    go.Padding(xaml::Thickness{20, 8, 20, 8});
    Name(go, "AMPIFY_WhatsNewClose", i18n::Text("whatsNew.go"));
    go.Click([dialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto shown = dialog.get()) shown.Hide();
        });
    });
    foot.Children().Append(go);
    return foot;
}

// The right side. The open track waits under the pointer, and while the keyboard moves in the panel.
controls::Grid BuildSide(UiService::Shared& shared, const State& state, const controls::ContentDialog& dialog,
                         const std::string& heading) {
    controls::Grid side;
    side.Background(Solid(0x000000, 0));  // so that the pointer counts between the rows too
    side.Padding(xaml::Thickness{20, 24, 12, 16});
    controls::Grid::SetColumn(side, 1);
    for (xaml::GridUnitType unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star, xaml::GridUnitType::Auto}) {
        controls::RowDefinition row;
        row.Height(xaml::GridLength{1, unit});
        side.RowDefinitions().Append(row);
    }
    controls::TextBlock title = PanelText(heading, 26, 700, false);
    title.Margin(xaml::Thickness{8, 0, 8, 14});
    automation::AutomationProperties::SetHeadingLevel(title, automation::Peers::AutomationHeadingLevel::Level1);
    side.Children().Append(title);
    controls::StackPanel tracks;
    animation::TransitionCollection moves;
    moves.Append(animation::RepositionThemeTransition());
    tracks.ChildrenTransitions(moves);
    for (std::size_t index = 0; index < state->screen.highlights.size(); index++) {
        if (index > 0) tracks.Children().Append(MakeDivider());
        tracks.Children().Append(BuildTrack(shared, state, dialog, index));
    }
    state->list = Scrolling(tracks);
    state->all = BuildAllChanges(ReleaseNotesOf(shared.kit));
    side.Children().Append(state->list);
    side.Children().Append(state->all);
    side.Children().Append(BuildFoot(state, dialog));
    if (state->screen.highlights.empty()) {
        ShowAll(state, true);
        state->allButton.Visibility(xaml::Visibility::Collapsed);  // nothing to go back to
    }
    side.PointerEntered([weak = std::weak_ptr(state)](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto live = weak.lock()) {
                live->pointerInside = true;
                HoldOrRun(*live);
            }
        });
    });
    side.PointerExited([weak = std::weak_ptr(state)](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto live = weak.lock()) {
                live->pointerInside = false;
                HoldOrRun(*live);
            }
        });
    });
    side.GotFocus([weak = std::weak_ptr(state)](auto&&, xaml::RoutedEventArgs const& args) noexcept {
        Guarded([&] {
            auto live = weak.lock();
            auto focused = args.OriginalSource().try_as<xaml::UIElement>();
            if (!live || !focused) return;
            live->keyboardInside = focused.FocusState() == xaml::FocusState::Keyboard;
            HoldOrRun(*live);
        });
    });
    return side;
}

// The size of the panel in its window: the cover goes when there is no room for both.
void Fit(const WhatsNew& state, const xaml::XamlRoot& window) {
    if (!window || !state.root) return;
    const auto size = window.Size();
    const double width = size.Width - 2 * kPanelWindowMargin;
    const bool alone = width < kNarrow;
    state.cover.Visibility(alone ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    state.root.ColumnDefinitions().GetAt(0).Width(xaml::GridLength{alone ? 0 : kCoverWidth, xaml::GridUnitType::Pixel});
    state.root.Width(std::max(1.0, std::min(alone ? kAloneWidth : kPanelWidth, width)));
    const double height = state.screen.highlights.size() > kFewTracks ? kTallHeight : kHeight;
    state.root.Height(std::max(1.0, std::min(height, size.Height - 2 * kTopbarHeight - kPanelWindowMargin)));
}

void Release(WhatsNew& state) {
    if (state.run) state.run.Stop();
    if (state.moving) state.moving.Stop();
    if (state.fluids && state.fluid) state.fluids->Drop(state.fluid);
    state = WhatsNew{};
}

std::string PreviousRelease(const std::filesystem::path& kit) {
    Settings state;
    state.Load(kit / kStateFile);
    return state.GetString(kPreviousVersionKey, "");
}

// Once the window can show it, and before it is built: a panel that would stop Apple Music must not come back at each start.
void RecordShown(const UiService::Shared& shared) {
    std::string error;
    if (Settings::UpdateFile(shared.kit / kStateFile, [](Settings& state) { MarkReleaseNotesShown(state, kKitVersion); }, error)) return;
    shared.journal.Write("What's new: state.txt not written, " + error);
}

}  // namespace

std::string_view ReleaseNotesOf(const std::filesystem::path& kit) {
    return NotesSince(kReleaseNotes, PreviousRelease(kit));
}

ReleaseScreen ReleaseScreenOf(const std::filesystem::path& kit) {
    const std::string previous = PreviousRelease(kit);
    if (std::optional<std::string> tried = ReadWholeFile(kit / kPreviewFile)) {
        ReleaseScreen screen = ReadReleaseScreen(*tried, i18n::Language(), previous, NewestReleaseIn(*tried));
        if (!screen.highlights.empty()) return screen;
    }
    return ReadReleaseScreen(kReleaseScreen, i18n::Language(), previous, kKitVersion);
}

controls::ContentDialog MakeWhatsNewDialog(UiService::Shared& shared, ReleaseScreen screen, const std::string& name,
                                           const xaml::XamlRoot& window) {
    RecordShown(shared);
    controls::ContentDialog dialog;
    if (auto style = ThemeResource(L"DefaultContentDialogStyle").try_as<xaml::Style>()) dialog.Style(style);
    WidenDialog(dialog);
    dialog.XamlRoot(window);
    const std::string heading = i18n::Text("whatsNew.title", {{"version", screen.version}});
    Name(dialog, name, heading);
    auto state = std::make_shared<WhatsNew>();
    state->screen = std::move(screen);
    state->root = TwoColumns(kCoverWidth);
    state->cover = BuildCover(state);
    state->root.Children().Append(state->cover);
    state->root.Children().Append(BuildSide(shared, state, dialog, heading));
    dialog.Content(state->root);
    Fit(*state, window);
    dialog.Opened([state](controls::ContentDialog const& sender, auto&&) noexcept {
        Guarded([&] {
            GiveDialogButtonsTextFont(sender);
            OpenTrack(state, 0);
        });
    });
    dialog.SizeChanged([weak = std::weak_ptr(state)](IInspectable const& sender, auto&&) noexcept {
        Guarded([&] {
            auto live = weak.lock();
            if (auto shown = sender.try_as<controls::ContentDialog>(); live && shown) Fit(*live, shown.XamlRoot());
        });
    });
    dialog.Closed([state](auto&&, auto&&) noexcept { Guarded([&] { Release(*state); }); });
    return dialog;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
