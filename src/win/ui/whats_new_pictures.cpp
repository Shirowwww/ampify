#include "whats_new_pictures.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <algorithm>
#include <array>
#include <cmath>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/theme/look.hpp"
#include "../xaml/xaml_ending.hpp"
#include "look_scene.hpp"
#include "ui_renderer_detail.hpp"

namespace ampify::win::ui_service_detail {

namespace {

namespace comp = winrt::Microsoft::UI::Composition;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;

comp::CubicBezierEasingFunction Landing(const comp::Compositor& compositor) {
    return compositor.CreateCubicBezierEasingFunction(float2{0.22f, 1.0f}, float2{0.36f, 1.0f});
}

xaml::FrameworkElement NumberPicture(const ReleaseScene& scene, dispatching::DispatcherQueueTimer& moving) {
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
    moving = number.DispatcherQueue().CreateTimer();
    moving.Interval(std::chrono::milliseconds(33));
    const auto begun = std::chrono::steady_clock::now();
    OnUiTick(moving, [number, write, scene, begun](dispatching::DispatcherQueueTimer const& timer, auto&&) {
        const double part = std::clamp((std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun)
                                            .count() - kCountMs / 2) / kCountMs, 0.0, 1.0);
        write(number, scene.from + (scene.to - scene.from) * (1 - std::pow(1 - part, 3)));
        if (part >= 1) timer.Stop();
    });
    moving.Start();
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

xaml::FrameworkElement LooksPicture(dispatching::DispatcherQueueTimer& moving) {
    constexpr double kSceneWidth = 304, kSceneHeight = 206;
    constexpr auto kNextLook = std::chrono::milliseconds(1500);
    auto scene = std::make_shared<LookScene>(kSceneWidth, kSceneHeight);
    xaml::FrameworkElement root = scene->Root();
    root.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    root.VerticalAlignment(xaml::VerticalAlignment::Center);
    scene->Show(SampleLooks()[0]);
    if (!MotionAllowed()) return root;
    moving = root.DispatcherQueue().CreateTimer();
    moving.Interval(kNextLook);
    OnUiTick(moving, [scene, shown = std::size_t{0}](auto&&, auto&&) mutable {
        const auto looks = SampleLooks();
        shown = (shown + 1) % looks.size();
        scene->Show(looks[shown]);
    });
    moving.Start();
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

// A song's line stays lit while the next ones wait, then the light moves down.
xaml::FrameworkElement LyricsPicture(dispatching::DispatcherQueueTimer& moving) {
    constexpr std::array<double, 6> kLines{212, 268, 176, 244, 292, 150};
    constexpr double kWaiting = 0.5;
    controls::StackPanel lines;
    lines.Spacing(20);
    lines.Width(*std::max_element(kLines.begin(), kLines.end()));
    lines.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    lines.VerticalAlignment(xaml::VerticalAlignment::Center);
    for (std::size_t index = 0; index < kLines.size(); index++) {
        controls::Border line;
        line.Width(kLines[index]);
        line.Height(18);
        line.CornerRadius(xaml::CornerRadius{9, 9, 9, 9});
        line.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        line.Background(Solid(0xffffff));
        line.Opacity(index == 1 ? 1 : kWaiting);
        line.OpacityTransition(xaml::ScalarTransition());
        lines.Children().Append(line);
    }
    if (!MotionAllowed()) return lines;
    moving = lines.DispatcherQueue().CreateTimer();
    moving.Interval(std::chrono::milliseconds(1100));
    OnUiTick(moving, [lines, sung = std::uint32_t{1}](auto&&, auto&&) mutable {
        lines.Children().GetAt(sung).Opacity(kWaiting);
        sung = (sung + 1) % lines.Children().Size();
        lines.Children().GetAt(sung).Opacity(1);
    });
    moving.Start();
    return lines;
}

controls::Border Block(double width, double height, double corner, std::uint32_t rgb, std::uint8_t alpha) {
    controls::Border block;
    block.Width(width);
    block.Height(height);
    block.CornerRadius(xaml::CornerRadius{corner, corner, corner, corner});
    block.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    block.Background(Solid(rgb, alpha));
    return block;
}

// A small dialog that takes the colours of one cover after the other.
xaml::FrameworkElement WindowPicture(dispatching::DispatcherQueueTimer& moving) {
    struct Cover {
        std::uint32_t surface, accent;
    };
    constexpr std::array<Cover, 4> kCovers{{{0x3a2019, 0xf0a673}, {0x10253a, 0x6fc3ee}, {0x2d1c42, 0xc3a2ff}, {0x17321f, 0x86dba4}}};
    constexpr std::array<double, 3> kNames{124, 92, 140};
    constexpr auto kEach = std::chrono::milliseconds(1600);
    controls::StackPanel window;
    window.Width(264);
    window.Padding(xaml::Thickness{18, 20, 18, 18});
    window.Spacing(14);
    window.CornerRadius(xaml::CornerRadius{12, 12, 12, 12});
    window.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    window.VerticalAlignment(xaml::VerticalAlignment::Center);
    window.Background(Solid(kCovers[0].surface));
    window.Children().Append(Block(104, 14, 7, 0xffffff, 235));
    for (double name : kNames) {
        controls::StackPanel row, texts;
        row.Orientation(controls::Orientation::Horizontal);
        row.Spacing(12);
        row.Children().Append(Block(40, 40, 6, 0xffffff, 60));
        texts.Spacing(8);
        texts.VerticalAlignment(xaml::VerticalAlignment::Center);
        texts.Children().Append(Block(name, 9, 4.5, 0xffffff, 210));
        texts.Children().Append(Block(name * 0.6, 8, 4, 0xffffff, 110));
        row.Children().Append(texts);
        window.Children().Append(row);
    }
    controls::Border button = Block(108, 30, 6, kCovers[0].accent, 255);
    button.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    window.Children().Append(button);
    if (!MotionAllowed()) return window;
    xaml::BrushTransition blend;
    blend.Duration(std::chrono::milliseconds(600));
    window.BackgroundTransition(blend);
    button.BackgroundTransition(blend);
    moving = window.DispatcherQueue().CreateTimer();
    moving.Interval(kEach);
    OnUiTick(moving, [window, button, kCovers, shown = std::size_t{0}](auto&&, auto&&) mutable {
        shown = (shown + 1) % kCovers.size();
        window.Background(Solid(kCovers[shown].surface));
        button.Background(Solid(kCovers[shown].accent));
    });
    moving.Start();
    return window;
}

}  // namespace

media::SolidColorBrush Solid(std::uint32_t rgb, std::uint8_t alpha) {
    return media::SolidColorBrush(winrt::Windows::UI::Color{alpha, static_cast<std::uint8_t>(rgb >> 16),
                                                            static_cast<std::uint8_t>(rgb >> 8), static_cast<std::uint8_t>(rgb)});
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

xaml::FrameworkElement HighlightPicture(const ReleaseScene& scene, dispatching::DispatcherQueueTimer& moving) {
    switch (scene.kind) {
        case ReleaseScene::Kind::Number: return NumberPicture(scene, moving);
        case ReleaseScene::Kind::Tiles: return TilesPicture();
        case ReleaseScene::Kind::Card: return CardPicture(scene);
        case ReleaseScene::Kind::Icon: return IconPicture(scene);
        case ReleaseScene::Kind::Looks: return LooksPicture(moving);
        case ReleaseScene::Kind::Bars: return BarsPicture();
        case ReleaseScene::Kind::Lyrics: return LyricsPicture(moving);
        case ReleaseScene::Kind::Window: return WindowPicture(moving);
        case ReleaseScene::Kind::Cover: break;
    }
    return nullptr;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
