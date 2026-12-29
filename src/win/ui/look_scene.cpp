#include <windows.h>
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include "look_scene.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <algorithm>
#include <cmath>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "../xaml/xaml_chrome.hpp"
#include "ui_motion.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace shapes = xaml::Shapes;

constexpr double kDrawnWidth = 340;       // the width the sizes below are thought at
constexpr double kProportion = 0.68;      // the height for that width
constexpr double kWindowWidth = 1360;     // of the window it stands for
constexpr double kMiniScale = 0.68;       // of the mini player, drawn larger than the main window
constexpr auto kMove = std::chrono::milliseconds(320);
constexpr auto kTurn = std::chrono::milliseconds(220);

winrt::Windows::UI::Color ColorOf(theme::Argb color) { return {color.a, color.r, color.g, color.b}; }

xaml::CornerRadius Round(double radius) { return {radius, radius, radius, radius}; }

xaml::Thickness At(double x, double y) { return {x, y, 0, 0}; }

// The scene's own cover, in the colours a theme that follows the cover is given (kSceneCover).
media::Brush CoverBrush() {
    media::LinearGradientBrush brush;
    brush.StartPoint({0, 0});
    brush.EndPoint({1, 1});
    for (std::size_t index = 0; index < theme::kSceneCover.size(); index++) {
        media::GradientStop stop;
        stop.Color(ColorOf(theme::kSceneCover[index]));
        stop.Offset(static_cast<double>(index) / (theme::kSceneCover.size() - 1));
        brush.GradientStops().Append(stop);
    }
    return brush;
}

}  // namespace

// One brush per colour of the look, shared by everything drawn in it: a frame of a move writes eight colours.
struct LookScene::Inks {
    media::SolidColorBrush window, page, sidebar, bar, text, muted, faint, accent;
};

namespace {

controls::Border Box(const controls::Panel& parent, double x, double y, double width, double height, double radius,
                     const media::Brush& ink, double opacity = 1) {
    controls::Border box;
    box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    box.VerticalAlignment(xaml::VerticalAlignment::Top);
    box.Margin(At(x, y));
    box.Width(width);
    box.Height(height);
    box.CornerRadius(Round(radius));
    box.Background(ink);
    box.Opacity(opacity);
    parent.Children().Append(box);
    return box;
}

// The cover: its colours, and a disc of light so it reads as a picture at any size.
void Cover(const controls::Panel& parent, double x, double y, double size, double radius) {
    controls::Border cover = Box(parent, x, y, size, size, radius, CoverBrush());
    shapes::Ellipse disc;
    disc.Width(size * 0.44);
    disc.Height(size * 0.44);
    disc.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    disc.VerticalAlignment(xaml::VerticalAlignment::Center);
    disc.Fill(media::SolidColorBrush(winrt::Windows::UI::Color{0x8C, 0xFF, 0xF3, 0xE0}));
    cover.Child(disc);
}

void Play(const controls::Panel& parent, double x, double y, double size, const media::Brush& ink) {
    shapes::Polygon play;
    play.Points().Append({0, 0});
    play.Points().Append({static_cast<float>(size * 0.86), static_cast<float>(size / 2)});
    play.Points().Append({0, static_cast<float>(size)});
    play.Fill(ink);
    play.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    play.VerticalAlignment(xaml::VerticalAlignment::Top);
    play.Margin(At(x, y));
    parent.Children().Append(play);
}

controls::Border Panel(const controls::Panel& parent, const media::Brush& ink, controls::Grid& inside) {
    controls::Border panel = Box(parent, 0, 0, 0, 0, 0, ink);
    inside = controls::Grid();
    panel.Child(inside);
    return panel;
}

void Place(const controls::Border& box, const theme::SceneBox& at, double radius) {
    box.Margin(At(at.x, at.y));
    box.Width(std::max(0.0, at.width));
    box.Height(std::max(0.0, at.height));
    box.CornerRadius(Round(std::min({radius, at.width / 2, at.height / 2})));
}

}  // namespace

LookScene::LookScene(double width) : LookScene(width, std::round(width * kProportion), true) {}

LookScene::LookScene(double width, double height) : LookScene(width, height, false) {}

LookScene::LookScene(double width, double height, bool whole)
    : m_width(width), m_height(height), m_unit(width / kDrawnWidth), m_scale(kWindowWidth / width),
      m_inks(std::make_shared<Inks>()) {
    controls::Grid stage;
    m_root = controls::Border();
    m_root.Width(m_width);
    m_root.Height(m_height);
    m_root.CornerRadius(Round(std::max(4.0, 9 * m_unit)));
    m_root.Background(m_inks->window);
    m_root.IsHitTestVisible(false);
    m_root.Child(stage);
    m_album = controls::Grid();
    stage.Children().Append(m_album);
    DrawAlbum();
    if (!whole) return;
    for (controls::Grid* view : {&m_full, &m_mini}) {
        *view = controls::Grid();
        view->Opacity(0);
        stage.Children().Append(*view);
    }
    DrawFullScreen();
    DrawMini();
}

void LookScene::DrawAlbum() {
    const double u = m_unit;
    const Inks& ink = *m_inks;
    controls::Grid inside;
    m_sidebar = Panel(m_album, ink.sidebar, inside);
    constexpr double kEntries[] = {34, 42, 28, 38, 46, 30};
    for (std::size_t index = 0; index < std::size(kEntries); index++) {
        const double y = (14 + 15 * static_cast<double>(index)) * u;
        const bool chosen = index == 2;
        const media::Brush& row = chosen ? ink.accent : ink.text;
        Box(inside, 8 * u, y, 7 * u, 7 * u, 2 * u, row, chosen ? 1 : 0.5);
        Box(inside, 21 * u, y + 1.5 * u, kEntries[index] * u, 4 * u, 2 * u, row, chosen ? 1 : 0.32);
    }

    m_page = Panel(m_album, ink.page, inside);
    Cover(inside, 16 * u, 16 * u, 62 * u, 4 * u);
    Box(inside, 90 * u, 24 * u, 78 * u, 9 * u, 3 * u, ink.text, 0.92);
    Box(inside, 90 * u, 39 * u, 52 * u, 5 * u, 2.5 * u, ink.accent);
    Box(inside, 90 * u, 58 * u, 44 * u, 16 * u, 5 * u, ink.accent);
    constexpr double kTracks[] = {92, 66, 108, 78, 98, 60};
    for (std::size_t index = 0; index < std::size(kTracks); index++) {
        const double y = (94 + 16 * static_cast<double>(index)) * u;
        controls::Border line = Box(inside, 16 * u, y - 6 * u, 0, std::max(1.0, 0.7 * u), 0, ink.text, 0.1);
        line.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        line.Width(std::numeric_limits<double>::quiet_NaN());
        line.Margin({16 * u, y - 6 * u, 16 * u, 0});
        Box(inside, 16 * u, y, 4 * u, 4 * u, 2 * u, ink.muted, 0.7);
        Box(inside, 28 * u, y, kTracks[index] * u, 4 * u, 2 * u, ink.text, 0.5);
    }

    m_bar = Panel(m_album, ink.bar, inside);
    controls::Grid song;
    song.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    Cover(song, 7 * u, 0, 18 * u, 3 * u);
    Box(song, 31 * u, 4 * u, 32 * u, 4 * u, 2 * u, ink.text, 0.85);
    Box(song, 31 * u, 11 * u, 22 * u, 3 * u, 1.5 * u, ink.muted, 0.8);
    controls::Grid transport;
    transport.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    Play(transport, 0, 0, 10 * u, ink.text);
    m_beside = Box(inside, 0, 0, 62 * u, 3 * u, 1.5 * u, ink.faint);
    m_beside.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    m_beside.VerticalAlignment(xaml::VerticalAlignment::Center);
    m_beside.Margin({0, 0, 12 * u, 0});
    m_under = Box(inside, 0, 0, 96 * u, 3 * u, 1.5 * u, ink.faint);
    m_under.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    m_under.VerticalAlignment(xaml::VerticalAlignment::Bottom);
    m_under.Margin({0, 0, 0, 5 * u});
    for (const xaml::FrameworkElement& track : {m_beside, m_under}) {
        controls::Border played;
        played.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        played.Width(track.Width() * 0.42);
        played.CornerRadius(Round(1.5 * u));
        played.Background(ink.accent);
        track.as<controls::Border>().Child(played);
    }
    for (const controls::Grid& part : {song, transport}) {
        part.VerticalAlignment(xaml::VerticalAlignment::Center);
        inside.Children().Append(part);
    }
}

void LookScene::DrawFullScreen() {
    const double u = m_unit;
    const double height = m_height;
    controls::Border back = Box(m_full, 0, 0, m_width, height, 0, CoverBrush());
    controls::Border veil;
    veil.Background(media::SolidColorBrush(winrt::Windows::UI::Color{0x73, 0, 0, 0}));
    back.Child(veil);
    const media::SolidColorBrush white(winrt::Windows::UI::Color{255, 255, 255, 255});
    const double cover = 112 * u;
    const double top = (height - cover) / 2 - 12 * u;
    Cover(m_full, 34 * u, top, cover, 5 * u);
    Box(m_full, 34 * u, top + cover + 9 * u, 70 * u, 6 * u, 3 * u, white, 0.95);
    Box(m_full, 34 * u, top + cover + 20 * u, 46 * u, 4 * u, 2 * u, white, 0.6);
    // The words: the line being sung in full, those around it fainter, as the player lights them.
    constexpr double kLines[] = {104, 126, 92, 118, 80};
    for (std::size_t index = 0; index < std::size(kLines); index++) {
        const bool sung = index == 1;
        Box(m_full, 178 * u, top + (6 + 23 * static_cast<double>(index)) * u, kLines[index] * u, 9 * u, 3 * u, white,
            sung ? 1 : 0.34);
    }
    controls::Border track = Box(m_full, 34 * u, height - 18 * u, m_width - 68 * u, 3 * u, 1.5 * u, white, 0.9);
    track.Background(media::SolidColorBrush(winrt::Windows::UI::Color{0x55, 255, 255, 255}));
    controls::Border played;
    played.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    played.Width((m_width - 68 * u) * 0.42);
    played.CornerRadius(Round(1.5 * u));
    played.Background(white);
    track.Child(played);
}

// Apple's mini player is the same in every theme: the cover's colours behind white words, in a window of 350 by 153.
void LookScene::DrawMini() {
    const double u = m_unit * kMiniScale;  // a pixel of that window
    Box(m_mini, 0, 0, m_width, m_height, 0, media::SolidColorBrush(winrt::Windows::UI::Color{255, 0x4A, 0x55, 0x68}));
    controls::Border window = Box(m_mini, (m_width - 350 * u) / 2, (m_height - 153 * u) / 2, 350 * u, 153 * u, 8 * u,
                                  CoverBrush());
    controls::Border veil;
    veil.CornerRadius(Round(8 * u));
    veil.Background(media::SolidColorBrush(winrt::Windows::UI::Color{0x99, 0, 0, 0}));
    window.Child(veil);
    controls::Grid inside;
    veil.Child(inside);
    const media::SolidColorBrush white(winrt::Windows::UI::Color{255, 255, 255, 255});
    Cover(inside, 16 * u, 16 * u, 60 * u, 4 * u);
    Box(inside, 116 * u, 32 * u, 118 * u, 9 * u, 4 * u, white, 0.95);
    Box(inside, 132 * u, 50 * u, 86 * u, 7 * u, 3.5 * u, white, 0.6);
    Box(inside, 70 * u, 94 * u, 210 * u, 4 * u, 2 * u, white, 0.3);
    Box(inside, 70 * u, 94 * u, 88 * u, 4 * u, 2 * u, white, 0.95);
    for (double x : {26.0, 302.0}) Box(inside, x * u, 93 * u, 22 * u, 6 * u, 3 * u, white, 0.5);
    for (double x : {168.0, 178.0}) Box(inside, x * u, 113 * u, 5 * u, 20 * u, 2 * u, white, 0.95);
    for (double x : {128.0, 208.0}) Box(inside, x * u, 118 * u, 16 * u, 10 * u, 3 * u, white, 0.9);
    for (double x : {30.0, 74.0, 262.0, 306.0}) Box(inside, x * u, 118 * u, 14 * u, 10 * u, 3 * u, white, 0.5);
}

void LookScene::Paint(const theme::Look& look, const theme::SceneBoxes& boxes) {
    m_look = look;
    m_boxes = boxes;
    Inks& ink = *m_inks;
    ink.window.Color(ColorOf(look.window));
    ink.page.Color(ColorOf(look.page));
    ink.sidebar.Color(ColorOf(look.sidebar));
    ink.bar.Color(ColorOf(look.bar));
    ink.text.Color(ColorOf(look.text));
    ink.muted.Color(ColorOf(look.muted));
    ink.faint.Color(ColorOf(theme::Blend(look.bar, look.text, 0.25)));
    ink.accent.Color(ColorOf(look.accent));
    Place(m_sidebar, boxes.sidebar, look.corner / m_scale * 1.6);  // a little rounder than to scale, to read this small
    Place(m_page, boxes.page, look.corner / m_scale * 1.6);
    Place(m_bar, boxes.bar, look.barCorner / m_scale * 1.6);
}

void LookScene::Show(const theme::Look& look) {
    const theme::SceneBoxes boxes = theme::PlaceScene(look, m_width, m_height, m_scale);
    const bool centred = look.place == theme::BarPlace::Centred;
    motion::FadeTo(m_under, centred ? 1.0 : 0.0, kTurn);
    motion::FadeTo(m_beside, centred ? 0.0 : 1.0, kTurn);
    if (!m_shown || !MotionAllowed()) {
        m_shown = true;
        m_frames.revoke();
        m_to = look;
        Paint(look, boxes);
        return;
    }
    if (look == m_to) return;
    m_from = m_look;  // from where a move under way stands
    m_fromBoxes = m_boxes;
    m_to = look;
    m_toBoxes = boxes;
    m_start = std::chrono::steady_clock::now();
    if (m_frames) return;
    m_frames = media::CompositionTarget::Rendering(winrt::auto_revoke, [weak = weak_from_this()](auto&&, auto&&) noexcept {
        try {
            if (auto scene = weak.lock()) scene->Step();
        } catch (...) {
            // A frame of XAML's own loop: nothing may escape it.
        }
    });
}

void LookScene::Step() {
    const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - m_start;
    const double part = std::clamp(spent / std::chrono::duration<double>(kMove), 0.0, 1.0);
    const double eased = 1 - std::pow(1 - part, 3);
    Paint(theme::Between(m_from, m_to, eased), theme::Between(m_fromBoxes, m_toBoxes, eased));
    if (part >= 1) m_frames.revoke();
}

void LookScene::Turn(View view) {
    if (!m_full || !m_mini) return;
    motion::FadeTo(m_album, view == View::Album ? 1.0 : 0.0, kTurn);
    motion::FadeTo(m_full, view == View::FullScreen ? 1.0 : 0.0, kTurn);
    motion::FadeTo(m_mini, view == View::Mini ? 1.0 : 0.0, kTurn);
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
