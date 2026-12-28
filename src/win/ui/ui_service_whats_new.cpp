// The panel of a release's changes (core/kit/release_screen.hpp): the release shown as an album, its cover moving on the
// left and its highlights listed as tracks on the right, one open at a time and each with its own picture on the cover.
// The list of every change is one click away. A release without highlights keeps the plain list (ui_service_pages.cpp).

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include <cmath>
#include <numbers>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/base/text_util.hpp"
#include "../../core/kit/kit_layout.hpp"
#include "../../core/kit/release_screen.hpp"
#include "../../core/kit/whats_new.hpp"
#include "../../core/theme/look.hpp"
#include "../../core/ui/topbar.hpp"
#include "../artwork/fluid_background.hpp"
#include "../theme/dialog_fonts.hpp"
#include "../xaml/xaml_ending.hpp"
#include "release_facts.hpp"
#include "look_scene.hpp"
#include "release_notes.hpp"
#include "ui_renderer_detail.hpp"

namespace ampify::win::ui_service_detail {

namespace {

namespace comp = winrt::Microsoft::UI::Composition;
namespace animation = media::Animation;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;

constexpr double kWidth = 900, kHeight = 540, kCoverWidth = 372;
constexpr double kAloneWidth = 540;  // without the cover, in a narrow window
constexpr double kNarrow = 780;
constexpr double kWindowMargin = 24;
constexpr double kVersionSize = 84;
constexpr auto kStay = std::chrono::seconds(7);  // a highlight on screen before the next one
constexpr double kDimmed = 0.58;                 // of the cover under a picture
constexpr char kPreviewFile[] = "whats_new.json";  // in the Ampify folder: tried there before it is built in

struct Track {
    controls::Button head{nullptr};
    xaml::FrameworkElement number{nullptr}, bars{nullptr}, more{nullptr};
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
    dispatching::DispatcherQueueTimer count{nullptr};
    std::unique_ptr<FluidBackgrounds> fluids;
    xaml::FrameworkElement fluid{nullptr};
};
using State = std::shared_ptr<WhatsNew>;

template <typename Work>
void Guarded(Work&& work) noexcept {
    try {
        work();
    } catch (...) {
        // A handler runs inside Apple Music's XAML frame: nothing may escape it.
    }
}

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

media::SolidColorBrush Solid(std::uint32_t rgb, std::uint8_t alpha = 255) {
    return media::SolidColorBrush(winrt::Windows::UI::Color{alpha, static_cast<std::uint8_t>(rgb >> 16),
                                                            static_cast<std::uint8_t>(rgb >> 8), static_cast<std::uint8_t>(rgb)});
}

// Text of the list beside the cover, larger than a settings row's; `dim` for what explains.
controls::TextBlock ListText(const std::string& text, double size, std::uint16_t weight, bool dim) {
    controls::TextBlock block = MakeText(std::wstring(Wide(text)), "body", dim);
    block.Opacity(1);  // the secondary brush is dim enough
    block.FontSize(size);
    block.LineHeight(std::round(size * 1.42));
    block.FontWeight(winrt::Windows::UI::Text::FontWeight{weight});
    return block;
}

controls::TextBlock CoverText(const std::string& text, double size, std::uint16_t weight) {
    controls::TextBlock block;
    block.Text(Wide(text));
    block.FontFamily(media::FontFamily(L"Segoe UI Variable Display, Segoe UI"));
    block.FontSize(size);
    block.FontWeight(winrt::Windows::UI::Text::FontWeight{weight});
    block.Foreground(Solid(0xffffff));
    block.TextLineBounds(xaml::TextLineBounds::Tight);
    return block;
}

comp::CubicBezierEasingFunction Landing(const comp::Compositor& compositor) {
    return compositor.CreateCubicBezierEasingFunction(float2{0.22f, 1.0f}, float2{0.36f, 1.0f});
}

// --- the pictures over the cover ---

xaml::FrameworkElement NumberPicture(const State& state, const ReleaseScene& scene) {
    constexpr double kCurveWidth = 300, kCurveHeight = 96;
    constexpr double kCountMs = 900;
    controls::StackPanel column;
    column.Spacing(20);
    column.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    column.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::TextBlock number = CoverText("", 92, 700);
    const std::string unit = scene.unit;
    auto write = [unit](const controls::TextBlock& block, double value) {
        block.Text(Wide(std::to_string(std::lround(value)) + unit));
    };
    column.Children().Append(number);

    // The curve goes the way the number does, drawn from left to right.
    auto curve = LoadXaml<xaml::Shapes::Path>(
        L"<Path " + std::wstring(kXmlns) + L" Stroke='White' StrokeThickness='3' StrokeLineJoin='Round' Data='M0 22 L24 14 L48 26 "
        L"L72 12 L96 24 L120 10 L144 22 C160 28 160 90 182 90 L300 90'/>");
    if (curve) {
        curve.Width(kCurveWidth);
        curve.Height(kCurveHeight);
        if (scene.to > scene.from) {
            media::ScaleTransform flip;
            flip.ScaleY(-1);
            flip.CenterY(kCurveHeight / 2);
            curve.RenderTransform(flip);
        }
        column.Children().Append(curve);
    }
    if (!MotionAllowed()) {
        write(number, scene.to);
        return column;
    }
    if (curve) {
        controls::Grid drawn;
        column.Children().RemoveAtEnd();
        drawn.Children().Append(curve);
        column.Children().Append(drawn);
        comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(drawn);
        comp::Compositor compositor = visual.Compositor();
        comp::InsetClip clip = compositor.CreateInsetClip(-4, -4, static_cast<float>(kCurveWidth), -4);
        visual.Clip(clip);
        comp::ScalarKeyFrameAnimation draw = compositor.CreateScalarKeyFrameAnimation();
        draw.InsertKeyFrame(1, -4, compositor.CreateLinearEasingFunction());
        draw.Duration(std::chrono::milliseconds(static_cast<int>(kCountMs * 1.5)));
        clip.StartAnimation(L"RightInset", draw);
    }
    write(number, scene.from);
    state->count = number.DispatcherQueue().CreateTimer();
    state->count.Interval(std::chrono::milliseconds(33));
    const auto begun = std::chrono::steady_clock::now();
    OnUiTick(state->count, [number, write, scene, begun](dispatching::DispatcherQueueTimer const& timer, auto&&) {
        const double part = std::clamp((std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun)
                                            .count() - kCountMs / 2) / kCountMs, 0.0, 1.0);
        write(number, scene.from + (scene.to - scene.from) * (1 - std::pow(1 - part, 3)));
        if (part >= 1) timer.Stop();
    });
    state->count.Start();
    return column;
}

xaml::FrameworkElement TilesPicture() {
    constexpr int kTiles = 16, kColumns = 4;
    constexpr double kSide = 56, kGroupWidth = 78, kStep = 69;
    constexpr std::array<std::uint32_t, 4> kColours{0xff7185, 0xffb36b, 0x8fb4d8, 0x7fd1ae};
    controls::Canvas canvas;
    canvas.Width(kGroupWidth * (kColumns - 1) + kSide);
    canvas.Height(kStep * (kColumns - 1) + kSide);
    canvas.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    canvas.VerticalAlignment(xaml::VerticalAlignment::Center);
    for (int index = 0; index < kTiles; index++) {
        const int from = index * 7 % kTiles;  // the shuffled place
        const int row = index % kColumns, column = index / kColumns;
        controls::Border tile;
        tile.Width(kSide);
        tile.Height(kSide);
        tile.CornerRadius(xaml::CornerRadius{10, 10, 10, 10});
        tile.Background(Solid(kColours[static_cast<std::size_t>(row)]));
        controls::Canvas::SetLeft(tile, column * kGroupWidth);
        controls::Canvas::SetTop(tile, row * kStep);
        canvas.Children().Append(tile);
        if (!MotionAllowed()) continue;
        comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(tile);
        xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(tile, true);
        comp::Compositor compositor = visual.Compositor();
        const float3 away{static_cast<float>((from % kColumns - column) * kGroupWidth),
                          static_cast<float>((from / kColumns - row) * kStep), 0};
        visual.Properties().InsertVector3(L"Translation", away);
        comp::Vector3KeyFrameAnimation move = compositor.CreateVector3KeyFrameAnimation();
        move.InsertKeyFrame(0, away);
        move.InsertKeyFrame(1, float3{0, 0, 0}, Landing(compositor));
        move.Duration(std::chrono::milliseconds(900));
        move.DelayTime(std::chrono::milliseconds(500 + index * 35));
        visual.StartAnimation(L"Translation", move);
    }
    return canvas;
}

xaml::FrameworkElement CardPicture(const ReleaseScene& scene) {
    controls::StackPanel card;
    card.Width(296);
    card.Padding(xaml::Thickness{14, 14, 14, 14});
    card.Spacing(12);
    card.CornerRadius(xaml::CornerRadius{12, 12, 12, 12});
    card.Background(Solid(0x232428));
    card.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    card.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::StackPanel song;
    song.Orientation(controls::Orientation::Horizontal);
    song.Spacing(12);
    if (auto art = LoadXaml<controls::Border>(
            L"<Border " + std::wstring(kXmlns) + L" Width='64' Height='64' CornerRadius='7'><Border.Background>"
            L"<LinearGradientBrush StartPoint='0.2,0' EndPoint='0.8,1'><GradientStop Color='#ffb36b'/><GradientStop Color='#e2506b' "
            L"Offset='.55'/><GradientStop Color='#4b2a63' Offset='1'/></LinearGradientBrush></Border.Background></Border>")) {
        song.Children().Append(art);
    }
    controls::StackPanel texts;
    texts.Spacing(8);
    texts.VerticalAlignment(xaml::VerticalAlignment::Center);
    texts.Children().Append(CoverText(scene.title, 15, 600));
    controls::TextBlock detail = CoverText(scene.detail, 13, 400);
    detail.Opacity(0.72);
    texts.Children().Append(detail);
    song.Children().Append(texts);
    card.Children().Append(song);
    if (scene.button.empty()) return card;
    controls::Border button;
    button.Background(Solid(0x43464d));
    button.CornerRadius(xaml::CornerRadius{6, 6, 6, 6});
    button.Padding(xaml::Thickness{8, 11, 8, 11});
    controls::TextBlock label = CoverText(scene.button, 13, 600);
    label.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    button.Child(label);
    card.Children().Append(button);
    return card;
}

xaml::FrameworkElement IconPicture(const ReleaseScene& scene) {
    controls::FontIcon icon;
    icon.FontFamily(media::FontFamily(L"Segoe Fluent Icons, Segoe MDL2 Assets"));
    const wchar_t glyph[] = {static_cast<wchar_t>(scene.glyph), L'\0'};
    icon.Glyph(glyph);
    icon.FontSize(132);
    icon.Foreground(Solid(0xffffff));
    return icon;
}

// Four windows that share nothing: their colours, where the bar stands, the gaps and the corners.
std::array<theme::Look, 4> SampleLooks() {
    const auto look = [](bool dark, std::array<theme::Argb, 5> panels, theme::Argb accent, double gap, double corner,
                         theme::BarPlace place, bool folded) {
        theme::Look made;
        made.dark = dark;
        made.window = panels[0];
        made.page = panels[1];
        made.sidebar = panels[2];
        made.bar = panels[3];
        made.card = panels[4];
        made.text = dark ? theme::Argb{255, 255, 255, 255} : theme::Argb{255, 0x22, 0x20, 0x24};
        made.muted = dark ? theme::Argb{140, 255, 255, 255} : theme::Argb{140, 0x22, 0x20, 0x24};
        made.accent = accent;
        made.gap = gap;
        made.corner = corner;
        made.barCorner = place == theme::BarPlace::Centred ? 32 : corner;
        made.barShare = place == theme::BarPlace::Centred ? 0.84 : 1;
        made.place = place;
        made.foldedSidebar = folded;
        return made;
    };
    const auto rgb = [](std::uint32_t value) {
        return theme::Argb{255, static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8),
                           static_cast<std::uint8_t>(value)};
    };
    using theme::BarPlace;
    return {look(true, {rgb(0x1c1c1e), rgb(0x242426), rgb(0x1c1c1e), rgb(0x2c2c2e), rgb(0x2f2f32)}, rgb(0xfa2d48), 0, 0, BarPlace::Top, false),
            look(false, {rgb(0xf3e8dc), rgb(0xfdf8f1), rgb(0xf7eee3), rgb(0xffffff), rgb(0xefe3d5)}, rgb(0xb0552d), 14, 16, BarPlace::Centred, false),
            look(true, {rgb(0x000000), rgb(0x141414), rgb(0x141414), rgb(0x000000), rgb(0x222222)}, rgb(0x1ed760), 10, 10, BarPlace::Bottom, true),
            look(true, {rgb(0x1a1530), rgb(0x272045), rgb(0x211a3c), rgb(0x34295c), rgb(0x34295c)}, rgb(0xb79cff), 12, 14, BarPlace::Centred, false)};
}

xaml::FrameworkElement LooksPicture(const State& state) {
    constexpr double kSceneWidth = 304, kSceneHeight = 206;
    constexpr auto kNextLook = std::chrono::milliseconds(1500);
    auto scene = std::make_shared<LookScene>(kSceneWidth, kSceneHeight);
    xaml::FrameworkElement root = scene->Root();
    root.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    root.VerticalAlignment(xaml::VerticalAlignment::Center);
    scene->Show(SampleLooks()[0]);
    if (!MotionAllowed()) return root;
    state->count = root.DispatcherQueue().CreateTimer();
    state->count.Interval(kNextLook);
    OnUiTick(state->count, [scene, shown = std::size_t{0}](auto&&, auto&&) mutable {
        const auto looks = SampleLooks();
        shown = (shown + 1) % looks.size();
        scene->Show(looks[shown]);
    });
    state->count.Start();
    return root;
}

xaml::FrameworkElement BarsPicture() {
    constexpr std::array<double, 7> kDays{0.42, 0.66, 0.38, 0.74, 0.58, 1.0, 0.82};
    constexpr double kBarWidth = 30, kTallest = 190, kBetween = 12;
    constexpr int kGrowMs = 700, kAfterMs = 60;
    controls::StackPanel chart;
    chart.Orientation(controls::Orientation::Horizontal);
    chart.Spacing(kBetween);
    chart.Height(kTallest);
    chart.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    chart.VerticalAlignment(xaml::VerticalAlignment::Center);
    const double best = *std::max_element(kDays.begin(), kDays.end());
    int index = 0;
    for (double day : kDays) {
        controls::Border bar;
        bar.Width(kBarWidth);
        bar.Height(day * kTallest);
        bar.VerticalAlignment(xaml::VerticalAlignment::Bottom);
        bar.CornerRadius(xaml::CornerRadius{8, 8, 8, 8});
        bar.Background(day == best ? Solid(0xffd2ae) : Solid(0xffffff, 130));
        const uirender::Entrance grow{uirender::Entrance::Move::GrowUp, kGrowMs, static_cast<double>(300 + kAfterMs * index++)};
        bar.Loaded([grow](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
            Guarded([&] { motion::Arrive(sender.as<xaml::FrameworkElement>(), grow); });
        });
        chart.Children().Append(bar);
    }
    return chart;
}

xaml::FrameworkElement PictureOf(const State& state, const ReleaseScene& scene) {
    switch (scene.kind) {
        case ReleaseScene::Kind::Number: return NumberPicture(state, scene);
        case ReleaseScene::Kind::Tiles: return TilesPicture();
        case ReleaseScene::Kind::Card: return CardPicture(scene);
        case ReleaseScene::Kind::Icon: return IconPicture(scene);
        case ReleaseScene::Kind::Looks: return LooksPicture(state);
        case ReleaseScene::Kind::Bars: return BarsPicture();
        case ReleaseScene::Kind::Cover: break;
    }
    return nullptr;
}

// The big number of the release makes room for a picture, and comes back with the cover alone.
void ShowPicture(const State& state, const ReleaseScene& scene) {
    constexpr float kSmall = 0.4f;
    if (state->count) state->count.Stop();
    state->count = nullptr;
    state->picture.Children().Clear();
    xaml::FrameworkElement picture = PictureOf(state, scene);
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

controls::Button PlainButton(const std::string& text) {
    auto button = LoadXaml<controls::Button>(L"<Button " + std::wstring(kXmlns) +
                                             L" Background='Transparent' BorderThickness='0' Padding='10,8,10,8' CornerRadius='6'/>");
    if (!button) button = controls::Button();
    button.FontFamily(media::FontFamily::XamlAutoFontFamily());
    if (!text.empty()) button.Content(winrt::box_value(Wide(text)));
    return button;
}

controls::Grid TwoColumns(double first) {
    controls::Grid grid;
    controls::ColumnDefinition left, right;
    left.Width(xaml::GridLength{first, xaml::GridUnitType::Pixel});
    right.Width(xaml::GridLength{1, xaml::GridUnitType::Star});
    grid.ColumnDefinitions().Append(left);
    grid.ColumnDefinitions().Append(right);
    return grid;
}

controls::StackPanel BuildTrack(UiService::Shared& shared, const State& state, const controls::ContentDialog& dialog,
                                std::size_t index) {
    constexpr double kIndent = 34;
    const ReleaseHighlight& highlight = state->screen.highlights[index];
    Track track;
    track.head = PlainButton("");
    track.head.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    track.head.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    track.head.Padding(xaml::Thickness{8, 14, 8, 14});
    Name(track.head, "AMPIFY_WhatsNewTrack" + std::to_string(index + 1), highlight.title);
    controls::Grid line = TwoColumns(kIndent - 8);
    track.number = ListText(std::to_string(index + 1), 15, 400, true);
    track.number.VerticalAlignment(xaml::VerticalAlignment::Center);
    track.bars = PlayingBars();
    controls::TextBlock title = ListText(highlight.title, 16, 600, false);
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
    more.Margin(xaml::Thickness{kIndent, 0, 12, 16});
    more.Spacing(8);
    more.Children().Append(ListText(highlight.text, 14, 400, true));
    if (highlight.opens != ReleaseTarget::None) {
        controls::HyperlinkButton open;
        open.FontFamily(media::FontFamily::XamlAutoFontFamily());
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

controls::ScrollViewer BuildAllChanges(std::string_view notes) {
    controls::StackPanel column;
    column.Spacing(8);
    column.Padding(xaml::Thickness{8, 0, 16, 8});
    for (const NoteBlock& block : ParseReleaseNotes(notes)) {
        const bool release = block.kind == NoteBlock::Kind::Release;
        const bool heading = release || block.kind == NoteBlock::Kind::Heading;
        controls::TextBlock text = ListText(block.text, release ? 20 : heading ? 15 : 14, heading ? 600 : 400, !heading);
        const bool first = column.Children().Size() == 0;
        if (heading && !first) text.Margin(xaml::Thickness{0, release ? 24.0 : 10.0, 0, 0});
        column.Children().Append(text);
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
    state->allButton = PlainButton(i18n::Text("whatsNew.all"));
    Name(state->allButton, "AMPIFY_WhatsNewAll", i18n::Text("whatsNew.all"));
    state->allButton.Click([weak = std::weak_ptr(state)](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto live = weak.lock()) ShowAll(live, !live->showsAll);
        });
    });
    if (!kReleaseNotes.empty()) foot.Children().Append(state->allButton);
    controls::Button go;
    MakeAccentButton(go);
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
    controls::TextBlock title = ListText(heading, 26, 700, false);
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
    const double width = size.Width - 2 * kWindowMargin;
    const bool alone = width < kNarrow;
    state.cover.Visibility(alone ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    state.root.ColumnDefinitions().GetAt(0).Width(xaml::GridLength{alone ? 0 : kCoverWidth, xaml::GridUnitType::Pixel});
    state.root.Width(std::max(1.0, std::min(alone ? kAloneWidth : kWidth, width)));
    state.root.Height(std::max(1.0, std::min(kHeight, size.Height - 2 * kTopbarHeight - kWindowMargin)));
}

void Release(WhatsNew& state) {
    if (state.run) state.run.Stop();
    if (state.count) state.count.Stop();
    if (state.fluids && state.fluid) state.fluids->Drop(state.fluid);
    state = WhatsNew{};
}

std::string PreviousRelease(const std::filesystem::path& kit) {
    Settings state;
    state.Load(kit / kStateFile);
    return state.GetString(kPreviousVersionKey, "");
}

// WinUI's dialog is 548 wide with a margin inside: this one is drawn up to its edges.
void WidenDialog(const controls::ContentDialog& dialog) {
    auto sizes = LoadXaml<xaml::ResourceDictionary>(
        L"<ResourceDictionary " + std::wstring(kXmlns) + L" xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml'>"
        L"<x:Double x:Key='ContentDialogMaxWidth'>900</x:Double><x:Double x:Key='ContentDialogMinWidth'>1</x:Double>"
        L"<Thickness x:Key='ContentDialogPadding'>0</Thickness><Thickness x:Key='ContentDialogTitleMargin'>0</Thickness>"
        L"<Thickness x:Key='ContentDialogContentMargin'>0</Thickness></ResourceDictionary>");
    if (sizes) dialog.Resources(sizes);
}

}  // namespace

std::string_view ReleaseNotesOf(const std::filesystem::path& kit) {
    return NotesSince(kReleaseNotes, PreviousRelease(kit));
}

std::optional<ReleaseScreen> ReleaseScreenOf(const std::filesystem::path& kit) {
    if (std::optional<std::string> tried = ReadWholeFile(kit / kPreviewFile)) {
        if (auto screen = ParseReleaseScreen(*tried, i18n::Language())) return screen;
    }
    std::optional<ReleaseScreen> screen = ParseReleaseScreen(kReleaseScreen, i18n::Language());
    if (!screen || screen->version == kKitVersion) return screen;
    if (!IsNewSince(screen->version, PreviousRelease(kit), kKitVersion)) return std::nullopt;
    screen->version = kKitVersion;  // the panel is about the update, whichever release brought its highlights
    return screen;
}

controls::ContentDialog MakeWhatsNewDialog(UiService::Shared& shared, ReleaseScreen screen, const std::string& name,
                                           const xaml::XamlRoot& window) {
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
