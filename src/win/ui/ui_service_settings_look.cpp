// The Look tab of Ampify's settings page: the installed themes by their pictures, their variants, ideas drawn with the
// theme in use, the bar, the sidebar, the corners and the gaps as small drawings, and the accent. Every choice shows in
// the scene beside them before it is made (LookTab).

#if defined(AMPIFY_WITH_XAML)

#include "look_tab.hpp"

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "../../core/base/settings_catalog.hpp"
#include "../../core/base/text_util.hpp"
#include "../../core/theme/accent.hpp"
#include "../../core/theme/files.hpp"
#include "../../core/theme/scheme_choice.hpp"
#include "../../core/theme/theme.hpp"
#include "../system/win_common.hpp"
#include "ui_motion.hpp"
#include "ui_renderer_detail.hpp"

namespace ampify::win::ui_service_detail {

namespace {

constexpr double kPicture = 16.0 / 9;

constexpr double kTileGap = 6;             // each tile has the room of its ring around it already
constexpr double kAccentFieldWidth = 110;  // "#RRGGBB" with room to type
constexpr std::size_t kIdeas = 3;
constexpr auto kFieldFade = std::chrono::milliseconds(150);

using Option = LookTab::Option;
using Question = LookTab::Question;

xaml::FrameworkElement Drawn(const std::wstring& tag, const std::wstring& rest) {
    return LoadKitXaml(L"<" + tag + L" " + KitXmlns() + L" " + rest).try_as<xaml::FrameworkElement>();
}

controls::Border Ring(double radius) {
    auto ring = Drawn(L"Border", L"BorderThickness='2' Opacity='0' IsHitTestVisible='False' "
                                 L"BorderBrush='{ThemeResource TextFillColorPrimaryBrush}'/>")
                    .try_as<controls::Border>();
    if (!ring) ring = controls::Border();
    ring.CornerRadius(xaml::CornerRadius{radius, radius, radius, radius});
    return ring;
}

}  // namespace

// A picture that is a button: `picture` with the ring of the choice around it, its label under it.
Option MakeTile(const std::string& id, const std::string& name, const std::string& label,
                const xaml::FrameworkElement& picture, bool centred) {
    constexpr double kRoom = 4;  // of the ring, around the picture
    Option option;
    option.name = name;
    option.button = PlainButton();
    controls::StackPanel face;
    face.Spacing(3);
    controls::Grid framed;
    framed.Background(media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));  // under the pointer as a whole
    picture.Margin(xaml::Thickness{kRoom, kRoom, kRoom, kRoom});
    framed.Children().Append(picture);
    controls::Border ring = Ring(10);
    framed.Children().Append(ring);
    option.ring = ring;
    face.Children().Append(framed);
    controls::TextBlock text = MakeText(Wide(label).c_str(), "caption", false);
    text.Margin(xaml::Thickness{kRoom + 1, 0, kRoom, 2});
    text.TextWrapping(centred ? xaml::TextWrapping::WrapWholeWords : xaml::TextWrapping::NoWrap);
    text.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    if (centred) text.TextAlignment(xaml::TextAlignment::Center);
    face.Children().Append(text);
    option.button.Content(face);
    option.button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    option.button.VerticalAlignment(xaml::VerticalAlignment::Top);
    if (name != label) controls::ToolTipService::SetToolTip(option.button, winrt::box_value(Wide(name)));
    Name(option.button, "AMPIFY_Look_" + id, name);
    motion::GiveUnderPointer(framed, 1.03f, 0.98f, [] { return true; });
    return option;
}

// A scene as a tile's picture, in the proportions of the themes' own.
xaml::FrameworkElement SceneTile(const std::shared_ptr<LookScene>& scene) {
    controls::Viewbox box;
    box.Child(scene->Root());
    return box;
}

std::shared_ptr<LookScene> TileScene() {
    constexpr double kWidth = 340;
    return std::make_shared<LookScene>(kWidth, std::round(kWidth / kPicture));
}

namespace {

xaml::FrameworkElement TileGrid(const std::vector<Option>& options, int most, double least) {
    std::vector<xaml::FrameworkElement> cells;
    for (const Option& option : options) cells.push_back(option.button);
    return MakeCells(cells, most, least, kTileGap);
}

// What a tile's scene is drawn with whenever what its option does changes.
std::function<void(const theme::Look&)> Draws(const std::shared_ptr<LookScene>& scene) {
    return [scene](const theme::Look& look) { scene->Show(look); };
}

std::optional<std::string> PreviewOf(const std::filesystem::path& folder) {
    std::error_code failed;
    for (const char* name : {"preview.jpg", "preview.png"}) {
        if (std::filesystem::is_regular_file(folder / name, failed)) return PathToUtf8(folder / name);
    }
    return std::nullopt;
}

// The theme's own picture, as wide as a tile gets on a screen at 200 %.
xaml::FrameworkElement PreviewPicture(const std::string& file) {
    constexpr int kDecoded = 440;
    media::Imaging::BitmapImage bitmap;
    bitmap.DecodePixelWidth(kDecoded);
    bitmap.UriSource(ImageUri(file));
    media::ImageBrush brush;
    brush.Stretch(media::Stretch::UniformToFill);
    brush.ImageSource(bitmap);
    controls::Border picture;
    picture.CornerRadius(xaml::CornerRadius{6, 6, 6, 6});
    picture.Background(brush);
    KeepProportions(picture, kPicture);
    // Let go of once it has opened: the picture holds the bitmap, whose handler holds the picture.
    auto opened = std::make_shared<winrt::event_token>();
    *opened = bitmap.ImageOpened([opened, shown = picture](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {
            const controls::Border picture = shown;
            sender.as<media::Imaging::BitmapImage>().ImageOpened(*opened);
            motion::ShowLoaded(picture);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return picture;
}

xaml::FrameworkElement MorePicture() {
    auto picture = Drawn(L"Border", L"CornerRadius='6' BorderThickness='1' Background='{ThemeResource ControlFillColorDefaultBrush}' "
                                    L"BorderBrush='{ThemeResource ControlStrokeColorDefaultBrush}'>"
                                    L"<FontIcon Glyph='&#xE719;' FontSize='20' "
                                    L"Foreground='{ThemeResource TextFillColorSecondaryBrush}'/></Border>");
    if (!picture) picture = controls::Border();
    KeepProportions(picture, kPicture);
    return picture;
}

// The installed themes, Apple Music's own look first, then the way to more of them.
xaml::FrameworkElement ThemeTiles(UiService::Shared& shared, const std::shared_ptr<LookTab>& tab) {
    const std::string active = uirender::ActiveThemeId(shared.kit);
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.cardTheme = active;
    }
    std::vector<Option> options;
    std::shared_ptr<LookScene> apple = TileScene();
    options.push_back(MakeTile("theme_none", i18n::Text("mods.themeNone"), i18n::Text("look.none"), SceneTile(apple), false));
    options.back().theme = "";
    options.back().draw = Draws(apple);
    auto ids = std::make_shared<std::vector<std::string>>(1, "");
    for (const uirender::ModEntry& theme : uirender::ListThemes(shared.kit)) {
        const std::string name = theme.NameIn(i18n::Language());
        const std::optional<std::string> file = PreviewOf(shared.kit / "themes" / Utf8ToPath(theme.id));
        std::shared_ptr<LookScene> scene = file ? nullptr : TileScene();
        options.push_back(MakeTile("theme_" + theme.id, name, name, file ? PreviewPicture(*file) : SceneTile(scene), false));
        options.back().theme = theme.id;
        if (scene) options.back().draw = Draws(scene);
        ids->push_back(theme.id);
    }
    Option more = MakeTile("theme_more", i18n::Text("look.moreThemes"), i18n::Text("look.moreThemes"), MorePicture(), false);
    more.click = [owner = &shared] { OpenMarketplace(*owner); };
    options.push_back(more);
    xaml::FrameworkElement tiles = TileGrid(options, 4, 124);
    tab->Ask("theme", {std::move(options), [ids](const Settings& settings) {
        const auto active = std::ranges::find(*ids, ActiveThemeId(settings));
        return active == ids->end() ? ids->size() + 1 : static_cast<std::size_t>(active - ids->begin());  // past "More themes"
    }});
    return tiles;
}

std::string VariantName(const std::string& scheme) {
    if (scheme == "Dark") return i18n::Text("look.dark");
    if (scheme == "Light") return i18n::Text("look.light");
    std::string name = scheme;
    std::ranges::replace(name, '-', ' ');
    return name;
}

winrt::Windows::UI::Color ColorOf(theme::Argb color) { return {255, color.r, color.g, color.b}; }

// Two halves of a disc: the variant's window and its accent.
xaml::FrameworkElement VariantDisc(theme::Argb window, theme::Argb accent) {
    media::LinearGradientBrush halves;
    halves.StartPoint({0, 0});
    halves.EndPoint({1, 1});
    for (const auto& [color, offset] : {std::pair{window, 0.0}, {window, 0.5}, {accent, 0.5}, {accent, 1.0}}) {
        media::GradientStop stop;
        stop.Color(ColorOf(color));
        stop.Offset(offset);
        halves.GradientStops().Append(stop);
    }
    auto disc = Drawn(L"Ellipse", L"Width='18' Height='18' StrokeThickness='1' "
                                  L"Stroke='{ThemeResource ControlStrongStrokeColorDefaultBrush}'/>")
                    .try_as<winrt::Microsoft::UI::Xaml::Shapes::Ellipse>();
    if (!disc) disc = winrt::Microsoft::UI::Xaml::Shapes::Ellipse();
    disc.Fill(halves);
    return disc;
}

Option VariantChip(const std::string& id, const std::string& name, const xaml::FrameworkElement& disc) {
    Option option;
    option.name = name;
    option.button = PlainButton();
    controls::Grid face;
    controls::StackPanel line;
    line.Orientation(controls::Orientation::Horizontal);
    line.Spacing(8);
    line.Margin(xaml::Thickness{8, 6, 12, 6});
    line.Children().Append(disc);
    controls::TextBlock text = MakeText(Wide(name).c_str(), "body", false);
    text.VerticalAlignment(xaml::VerticalAlignment::Center);
    line.Children().Append(text);
    face.Children().Append(line);
    controls::Border ring = Ring(8);
    face.Children().Append(ring);
    option.ring = ring;
    option.button.Content(face);
    Name(option.button, "AMPIFY_Look_variant_" + id, name);
    return option;
}

// The variants of the theme in use, and Windows' own mode when it has a dark and a light one. False with one or none.
bool FillVariants(UiService::Shared& shared, const std::shared_ptr<LookTab>& tab, const controls::Panel& host) {
    host.Children().Clear();
    const Settings now = tab->Now();
    const std::string active = ActiveThemeId(now);
    std::vector<std::string> schemes;
    std::string byDefault;
    if (!active.empty()) {
        theme::FolderFiles files(shared.kit / "themes" / Utf8ToPath(active));
        schemes = theme::ReadSchemes(files);
        byDefault = theme::ReadDefaultScheme(files);
    }
    if (schemes.size() < 2) {
        tab->Ask("variant", {});
        return false;
    }
    std::vector<Option> options;
    bool anyDark = false;
    bool anyLight = false;
    // A schedule chooses by the hour and wins over the scheme: a click means this one, now.
    auto change = [&now](const std::string& scheme) {
        theme::SettingsChange picked{{kThemeSchemeKey, scheme}};
        if (now.Get(kThemeScheduleKey)) picked[kThemeScheduleKey] = std::nullopt;
        return picked;
    };
    for (const std::string& scheme : schemes) {
        const theme::Look look = tab->LookWith(change(scheme));
        (look.dark ? anyDark : anyLight) = true;
        options.push_back(VariantChip(scheme, VariantName(scheme), VariantDisc(look.window, look.accent)));
        options.back().change = change(scheme);
    }
    if (anyDark && anyLight) {
        constexpr theme::Argb kLight{255, 0xF3, 0xF3, 0xF3};
        constexpr theme::Argb kDark{255, 0x20, 0x20, 0x20};
        options.push_back(VariantChip("auto", i18n::Text("look.likeWindows"), VariantDisc(kLight, kDark)));
        options.back().change = change("auto");
    }
    for (const Option& option : options) host.Children().Append(option.button);
    tab->Ask("variant", {std::move(options), [schemes, byDefault](const Settings& settings) {
        const std::string wanted = settings.GetString(kThemeSchemeKey, "");
        if (wanted == "auto" && settings.GetString(kThemeScheduleKey, "").empty()) return schemes.size();
        const std::string shown = theme::ChooseScheme(wanted, settings.GetString(kThemeScheduleKey, ""), schemes,
                                                      {SystemUsesDarkMode(), LocalMinute()}, byDefault).scheme;
        return static_cast<std::size_t>(std::ranges::find(schemes, shown) - schemes.begin());
    }});
    return true;
}

// Three looks to take in one click with the theme in use, drawn as they would be.
void FillIdeas(UiService::Shared& shared, const std::shared_ptr<LookTab>& tab, const controls::Panel& host) {
    host.Children().Clear();
    std::vector<Option> options;
    for (const theme::LookIdea& idea : theme::LookIdeas(shared.kit, tab->Now(), SystemUsesDarkMode(), kIdeas)) {
        const std::string name = i18n::Text(idea.textKey);
        std::shared_ptr<LookScene> scene = TileScene();
        options.push_back(MakeTile(idea.textKey, name, name, SceneTile(scene), false));
        options.back().change = idea.change;
        options.back().draw = Draws(scene);
    }
    if (!options.empty()) host.Children().Append(TileGrid(options, static_cast<int>(kIdeas), 120));
    tab->Ask("ideas", {std::move(options), nullptr});
}

// What the tab shows of the theme in use and of the snippets switched on, filled again when the theme changes.
struct LookHosts {
    controls::StackPanel variants{nullptr};
    std::size_t variantRow = 0;
    controls::StackPanel theme{nullptr};
    std::size_t themeRow = 0;
    controls::TextBlock ideasTitle{nullptr};
    controls::StackPanel ideas{nullptr};
    controls::StackPanel snippets{nullptr};
    std::size_t snippetRow = 0;
};

// The theme's own settings, folded under its variants. The row is hidden when it declares none.
std::string FillThemeSettings(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, const LookHosts& hosts) {
    hosts.theme.Children().Clear();
    nav->rows[hosts.themeRow].folds.clear();
    if (std::optional<uirender::ModEntry> theme = uirender::ActiveThemeSettings(shared.kit)) {
        const std::string title = i18n::Text("look.themeSettings", {{"theme", theme->NameIn(i18n::Language())}});
        hosts.theme.Children().Append(AddSettingsFold(shared, nav, hosts.themeRow, *theme, true, title));
    }
    const std::string active = uirender::ActiveThemeId(shared.kit);
    for (const uirender::ModEntry& theme : uirender::ListThemes(shared.kit)) {
        if (theme.id == active) return theme.NameIn(i18n::Language());
    }
    return i18n::Text("look.none");
}

void FillLook(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, const LookHosts& hosts) {
    if (!nav || !nav->look || hosts.themeRow >= nav->rows.size() || hosts.snippetRow >= nav->rows.size()) return;
    const std::string name = FillThemeSettings(shared, nav, hosts);
    const bool several = FillVariants(shared, nav->look, hosts.variants);
    nav->rows[hosts.variantRow].text = several ? settings_panel::SettingText{i18n::Text("look.variant"), ""} : settings_panel::SettingText{};
    hosts.ideasTitle.Text(Wide(i18n::Text("look.ideas", {{"theme", name}})));
    FillIdeas(shared, nav->look, hosts.ideas);
    hosts.snippets.Children().Clear();
    nav->rows[hosts.snippetRow].folds.clear();
    for (const uirender::ModEntry& snippet : uirender::EnabledSnippetSettings(shared.kit)) {
        const xaml::FrameworkElement divider = hosts.snippets.Children().Size() > 0 ? MakeDivider() : nullptr;
        if (divider) hosts.snippets.Children().Append(divider);
        hosts.snippets.Children().Append(AddSettingsFold(shared, nav, hosts.snippetRow, snippet, true));
        nav->rows[hosts.snippetRow].folds.back().divider = divider;
    }
    ShowSettingsState(shared, *nav, false);
    RefreshReach(shared);  // the tab's own rings and pictures too
}

// The drawings of the layout: a window in a few strokes, in the colours of the page's own texts.
constexpr wchar_t kStrong[] = L" Background='{ThemeResource TextFillColorPrimaryBrush}'";
constexpr wchar_t kFaint[] = L" Background='{ThemeResource TextFillColorDisabledBrush}'";

std::wstring Px(double value) { return std::to_wstring(static_cast<int>(std::lround(value))); }

xaml::FrameworkElement Drawing(const std::wstring& inside) {
    auto drawing = Drawn(L"Grid", L"Height='48' CornerRadius='6' BorderThickness='1' Padding='7' "
                                  L"Background='{ThemeResource ControlFillColorDefaultBrush}' "
                                  L"BorderBrush='{ThemeResource ControlStrokeColorDefaultBrush}'>" + inside + L"</Grid>");
    return drawing ? drawing : controls::Border();
}

std::wstring BarDrawing(theme::BarPlace place) {
    const bool top = place == theme::BarPlace::Top;
    const std::wstring page = std::wstring(L"<Border CornerRadius='2' Opacity='0.55' Margin='") + (top ? L"0,10,0,0" : L"0,0,0,10") + L"'" + kFaint + L"/>";
    if (place == theme::BarPlace::Centred) {
        return page + L"<StackPanel VerticalAlignment='Bottom' HorizontalAlignment='Center' Spacing='2'>"
                      L"<Border Width='8' Height='4' CornerRadius='2'" + kStrong + L"/><Border Width='34' Height='2' CornerRadius='1'" +
               kStrong + L"/></StackPanel>";
    }
    return page + L"<Border Height='7' CornerRadius='2' VerticalAlignment='" + (top ? L"Top" : L"Bottom") + L"'" + kStrong + L"/>";
}

std::wstring SidebarDrawing(bool folded) {
    const std::wstring width = folded ? L"6" : L"20";
    return L"<Border HorizontalAlignment='Left' CornerRadius='2' Width='" + width + L"'" + kStrong +
           L"/><Border CornerRadius='2' Opacity='0.55' Margin='" + (folded ? L"9" : L"23") + L",0,0,0'" + kFaint + L"/>";
}

// The corner of a panel, near enough to be seen.
std::wstring CornerDrawing(double radius) {
    return L"<Border Margin='10,4,-7,-7' BorderThickness='2,2,0,0' BorderBrush='{ThemeResource TextFillColorPrimaryBrush}' "
           L"CornerRadius='" + Px(radius) + L",0,0,0'/>";
}

std::wstring GapDrawing(double gap) {
    const double shown = gap * 0.45;
    return L"<Border HorizontalAlignment='Left' CornerRadius='2' Width='18' Margin='0," + Px(shown / 2) + L",0," + Px(shown / 2) + L"'" + kStrong +
           L"/><Border CornerRadius='2' Opacity='0.55' Margin='" + Px(18 + shown) + L"," + Px(shown / 2) + L",0," + Px(shown / 2) + L"'" + kFaint + L"/>";
}

struct DrawnValue {
    const char* value;
    const char* labelKey;  // short, under the drawing; the choice's own text is its name
    std::function<std::wstring(const theme::Look&)> drawing;
};

// A choice of the layout as a row of drawings. The one that leaves it to the theme draws what the theme in use does.
void AddDrawnRow(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, const controls::StackPanel& rows,
                 const uirender::TweakChoice& choice, const std::vector<DrawnValue>& values, double least) {
    controls::StackPanel titles;
    controls::StackPanel line;
    line.Orientation(controls::Orientation::Horizontal);
    line.Spacing(8);
    controls::TextBlock title = MakeText(Wide(i18n::Text(choice.labelKey)).c_str(), "body", false, &shared.probe);
    controls::ToolTipService::SetToolTip(title, winrt::box_value(Wide(i18n::Text(choice.helpKey))));
    line.Children().Append(title);
    controls::Border mark = NewMark(shared, choice.key);
    if (mark) line.Children().Append(mark);
    titles.Children().Append(line);

    std::vector<Option> options;
    settings_panel::SettingText text{i18n::Text(choice.labelKey), i18n::Text(choice.helpKey)};
    for (const DrawnValue& value : values) {
        auto offered = std::ranges::find(choice.options, value.value, [](const auto& option) { return option.first; });
        const std::string name = offered == choice.options.end() ? i18n::Text(value.labelKey) : i18n::Text(offered->second);
        controls::Border host;
        options.push_back(MakeTile(choice.key + "_" + value.value, name, i18n::Text(value.labelKey), host, true));
        options.back().change = {{choice.key, value.value}};
        auto drawn = std::make_shared<std::wstring>();
        options.back().draw = [host, drawn, drawing = value.drawing](const theme::Look& look) {
            std::wstring inside = drawing(look);
            if (inside == *drawn) return;
            host.Child(Drawing(inside));
            *drawn = std::move(inside);
        };
        text.description += " " + name;
    }
    xaml::FrameworkElement tiles = TileGrid(options, static_cast<int>(options.size()), least);
    controls::StackPanel row;
    row.Spacing(6);
    row.Children().Append(titles);
    ReachParts reach{titles, tiles, ReachLine(shared)};
    row.Children().Append(reach.reason);
    row.Children().Append(tiles);
    shared.tweakReach[choice.key] = reach;
    if (mark) {
        for (const Option& option : options) {
            option.button.Click([seen = SeenOnce(shared, mark, choice.key)](auto const&, auto const&) noexcept { seen(); });
        }
    }
    auto offered = std::make_shared<std::vector<std::string>>();
    for (const DrawnValue& value : values) offered->push_back(value.value);
    nav->look->Ask(choice.key, {std::move(options), [offered, key = choice.key](const Settings& settings) {
        return static_cast<std::size_t>(std::ranges::find(*offered, ChoiceOf(settings, key)) - offered->begin());
    }});
    nav->rowOfKey[choice.key] = AddSettingsRow(*nav, rows, row, std::move(text));
}

void AddLayoutRows(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, const controls::StackPanel& rows) {
    using theme::BarPlace;
    using theme::Look;
    const auto bar = [](BarPlace place) { return [place](const Look&) { return BarDrawing(place); }; };
    const auto corner = [](double radius) { return [radius](const Look&) { return CornerDrawing(radius); }; };
    const auto gap = [](double pixels) { return [pixels](const Look&) { return GapDrawing(pixels); }; };
    const auto sidebar = [](bool folded) { return [folded](const Look&) { return SidebarDrawing(folded); }; };
    AddDrawnRow(shared, nav, rows, uirender::PlaybarChoice(shared.kit),
                {{"theme", "look.asTheme", [](const Look& look) { return BarDrawing(look.place); }},
                 {"top", "look.top", bar(BarPlace::Top)},
                 {"bottom", "look.bottom", bar(BarPlace::Bottom)},
                 {"centred", "look.centred", bar(BarPlace::Centred)}}, 84);
    AddDrawnRow(shared, nav, rows, uirender::SidebarChoice(shared.kit),
                {{"open", "look.open", sidebar(false)}, {"hover", "look.folded", sidebar(true)}}, 84);
    AddDrawnRow(shared, nav, rows, uirender::PanelCornersChoice(shared.kit),
                {{"theme", "look.asTheme", [](const Look& look) { return CornerDrawing(look.corner); }},
                 {"square", "tweaks.panelCorners.square", corner(0)},
                 {"slight", "tweaks.panelCorners.slight", corner(8)},
                 {"round", "tweaks.panelCorners.round", corner(16)},
                 {"rounder", "tweaks.panelCorners.rounder", corner(24)}}, 76);
    AddDrawnRow(shared, nav, rows, uirender::PanelGapChoice(shared.kit),
                {{"theme", "look.asTheme", [](const Look& look) { return GapDrawing(look.gap); }},
                 {"none", "tweaks.panelGap.none", gap(0)},
                 {"small", "tweaks.panelGap.small", gap(6)},
                 {"medium", "tweaks.panelGap.medium", gap(12)},
                 {"large", "tweaks.panelGap.large", gap(20)}}, 76);
    AddTweakRow(shared, *nav, rows, uirender::SongRoomChoice(shared.kit));
    AddTweakRow(shared, *nav, rows, uirender::SidebarSelectionChoice(shared.kit));
}

std::optional<std::string> AccentDigits(const std::string& typed) {
    const std::optional<theme::Argb> color = theme::ParseAccent(typed);
    if (!color) return std::nullopt;
    return theme::ToXamlColor(*color).substr(3);
}

// The hex field of a custom accent, taken when it is left or on Enter. A colour that does not read puts the last one
// back.
controls::TextBox AccentField(UiService::Shared& shared, const std::shared_ptr<LookTab>& tab, const std::string& value) {
    controls::TextBox box;
    if (shared.probe.textBox) box.Style(shared.probe.textBox);
    box.Width(kAccentFieldWidth);
    box.MaxLength(7);
    box.PlaceholderText(L"#RRGGBB");
    box.Text(Wide(uirender::AccentFieldText(value)));
    Name(box, "AMPIFY_AccentCustom", i18n::Text("accent.custom"));
    auto commit = [weak = std::weak_ptr(tab)](const controls::TextBox& field) {
        auto live = weak.lock();
        const std::string typed = Utf8(field.Text());
        if (!live || typed.empty()) return;
        if (std::optional<std::string> digits = AccentDigits(typed)) {
            live->Choose({{kThemeAccentKey, *digits}}, "#" + *digits);
        } else {
            field.Text(Wide(uirender::AccentFieldText(live->Now().GetString(kThemeAccentKey, ""))));
        }
    };
    box.LostFocus([commit](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {
            commit(sender.as<controls::TextBox>());
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    box.KeyDown([commit](IInspectable const& sender, xaml::Input::KeyRoutedEventArgs const& args) noexcept {
        try {
            if (args.Key() == winrt::Windows::System::VirtualKey::Enter) commit(sender.as<controls::TextBox>());
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return box;
}

// What a swatch shows: the theme's own accent as a ring, the artwork's as the colours of a cover, a preset as its
// colour, "custom" as a plus.
xaml::FrameworkElement SwatchFace(const std::string& value, bool custom) {
    if (custom) return Drawn(L"FontIcon", L"Glyph='&#xE710;' FontSize='12'/>");  // Add, in Segoe Fluent Icons
    if (value.empty()) {
        return Drawn(L"Ellipse", L"Width='18' Height='18' StrokeThickness='2' Stroke='{ThemeResource TextFillColorSecondaryBrush}'/>");
    }
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse dot;
    dot.Width(18);
    dot.Height(18);
    if (value == uirender::kArtworkAccent) {
        media::LinearGradientBrush blend;
        blend.StartPoint({0, 0});
        blend.EndPoint({1, 1});
        for (std::size_t index = 0; index < theme::kSceneCover.size(); index++) {
            media::GradientStop stop;
            stop.Color(ColorOf(theme::kSceneCover[index]));
            stop.Offset(static_cast<double>(index) / (theme::kSceneCover.size() - 1));
            blend.GradientStops().Append(stop);
        }
        dot.Fill(blend);
    } else if (std::optional<theme::Argb> color = theme::ParseAccent(value)) {
        dot.Fill(media::SolidColorBrush(ColorOf(*color)));
    }
    return dot;
}

Option Swatch(const std::string& value, bool custom, const std::string& name) {
    constexpr double kSize = 30;
    Option option;
    option.name = name;
    option.button = PlainButton();
    controls::Grid face;
    face.Width(kSize);
    face.Height(kSize);
    face.Background(media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
    controls::Border ring = Ring(kSize / 2);
    face.Children().Append(ring);
    option.ring = ring;
    if (xaml::FrameworkElement inner = SwatchFace(value, custom)) {
        inner.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        inner.VerticalAlignment(xaml::VerticalAlignment::Center);
        face.Children().Append(inner);
    }
    option.button.Content(face);
    controls::ToolTipService::SetToolTip(option.button, winrt::box_value(Wide(name)));
    Name(option.button, "AMPIFY_Accent_" + (custom ? std::string("custom") : value.empty() ? std::string("theme") : value), name);
    motion::GiveUnderPointer(face, 1.1f, 0.94f, [] { return true; });
    option.change = {{kThemeAccentKey, value.empty() ? std::nullopt : std::optional(value)}};
    return option;
}

// The accent over the theme's: the theme's own, a preset, the artwork's, or a colour typed in hex (the plus shows the
// field, which keeps its place while hidden).
void AddAccentRow(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, const controls::StackPanel& rows) {
    auto values = std::make_shared<std::vector<std::string>>(1, "");
    std::vector<Option> options;
    options.push_back(Swatch("", false, i18n::Text("accent.theme")));
    for (const uirender::AccentPreset& preset : uirender::AccentPresets()) {
        values->push_back(preset.value);
        options.push_back(Swatch(preset.value, false, i18n::Text(preset.textKey)));
    }
    values->push_back(uirender::kArtworkAccent);
    options.push_back(Swatch(uirender::kArtworkAccent, false, i18n::Text("accent.artwork")));
    options.push_back(Swatch("", true, i18n::Text("accent.custom")));

    const std::string chosen = uirender::ChosenAccent(shared.kit);
    const bool typed = std::ranges::find(*values, chosen) == values->end();
    controls::TextBox field = AccentField(shared, nav->look, typed ? chosen : "");
    auto showField = [field](bool shown) {
        motion::FadeTo(field, shown ? 1.0 : 0.0, kFieldFade);
        field.IsEnabled(shown);  // out of the Tab order while hidden, and out of screen readers' tree
        automation::AutomationProperties::SetAccessibilityView(
            field, shown ? automation::Peers::AccessibilityView::Content : automation::Peers::AccessibilityView::Raw);
    };
    showField(typed);
    options.back().click = [field, showField] {
        showField(true);
        field.Focus(xaml::FocusState::Programmatic);
    };

    controls::StackPanel swatches;
    swatches.Orientation(controls::Orientation::Horizontal);
    swatches.Spacing(3);
    Name(swatches, "AMPIFY_AccentChoice", i18n::Text("accent.title"));
    for (const Option& option : options) swatches.Children().Append(option.button);
    swatches.Children().Append(field);
    controls::StackPanel row;
    row.Spacing(6);
    row.Children().Append(MakeText(Wide(i18n::Text("accent.title")).c_str(), "body", false, &shared.probe));
    row.Children().Append(swatches);
    nav->look->Ask("accent", {std::move(options), [values, field, showField](const Settings& settings) {
        const std::string accent = settings.GetString(kThemeAccentKey, "");
        const std::string wanted = theme::IsArtworkAccent(accent) ? std::string(uirender::kArtworkAccent) : AccentDigits(accent).value_or("");
        const std::size_t index = static_cast<std::size_t>(std::ranges::find(*values, wanted) - values->begin());
        if (field.FocusState() == xaml::FocusState::Unfocused) {  // else it is being typed in
            const bool typed = index == values->size();
            field.Text(typed ? Wide(uirender::AccentFieldText(wanted)) : winrt::hstring{});  // Undo changes it too
            showField(typed);
        }
        return index;
    }});
    nav->rowOfKey[kThemeAccentKey] =
        AddSettingsRow(*nav, rows, row, {i18n::Text("accent.title"), i18n::Text("accent.help")});
}

}  // namespace

// A button that draws nothing of its own: what it holds says it is one.
controls::Button PlainButton() {
    controls::Button button;
    button.Padding(xaml::Thickness{0, 0, 0, 0});
    button.MinWidth(0);
    button.MinHeight(0);
    button.BorderThickness(xaml::Thickness{0, 0, 0, 0});
    button.CornerRadius(xaml::CornerRadius{8, 8, 8, 8});
    button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    button.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
    const media::SolidColorBrush clear(winrt::Windows::UI::Color{0, 0, 0, 0});
    button.Background(clear);
    auto resources = button.Resources();
    for (const wchar_t* key : {L"ButtonBackgroundPointerOver", L"ButtonBackgroundPressed", L"ButtonBackgroundDisabled",
                               L"ButtonBorderBrushPointerOver", L"ButtonBorderBrushPressed", L"ButtonBorderBrushDisabled"}) {
        resources.Insert(winrt::box_value(key), clear);
    }
    return button;
}

// The look, in the order people set it: the theme by its picture, its variant and its own settings; ideas to take as
// they are; what holds for every theme (the bar, the sidebar, the corners, the accent, the glass); the settings of the
// snippets switched on; the order last.
void AddLookPane(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav) {
    controls::StackPanel pane = AddSettingsPane(shared, *nav, "mods.look");
    controls::StackPanel groups;
    groups.Spacing(pane.Spacing());
    auto hosts = std::make_shared<LookHosts>();
    UiService::Shared* owner = &shared;
    std::weak_ptr<SettingsNav> weak = nav;
    auto look = std::make_shared<LookTab>(shared, [owner, weak, hosts] { FillLook(*owner, weak.lock(), *hosts); });
    nav->look = look;
    pane.Children().Append(look->Lay(groups));
    nav->panes.back().groups = groups;
    nav->panes.back().aside = look->Aside();

    controls::StackPanel theme = AddSettingsGroup(shared, *nav, "Look", "mods.theme", "");
    std::string names = i18n::Text("mods.themeHelp");
    for (const uirender::ModEntry& entry : uirender::ListThemes(shared.kit)) names += " " + entry.NameIn(i18n::Language());
    AddSettingsRow(*nav, theme, ThemeTiles(shared, look), {i18n::Text("mods.theme"), names});
    hosts->variants = controls::StackPanel();
    hosts->variants.Orientation(controls::Orientation::Horizontal);
    hosts->variants.Spacing(4);
    controls::ScrollViewer chips;  // a theme with many of them, in a narrow page
    chips.HorizontalScrollMode(controls::ScrollMode::Auto);
    chips.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    chips.VerticalScrollMode(controls::ScrollMode::Disabled);
    chips.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
    chips.Content(hosts->variants);
    hosts->variantRow = AddSettingsRow(*nav, theme, chips, {});
    hosts->theme = controls::StackPanel();
    hosts->themeRow = AddSettingsRow(*nav, theme, hosts->theme, {});

    controls::StackPanel ideas = AddSettingsGroup(shared, *nav, "Ideas", "look.ideas", "");
    hosts->ideasTitle = nav->groups.back().whole.as<controls::StackPanel>().Children().GetAt(0).as<controls::TextBlock>();
    hosts->ideas = controls::StackPanel();
    AddSettingsRow(*nav, ideas, hosts->ideas, {i18n::Text("look.ideas", {{"theme", ""}}), ""});

    AddLayoutRows(shared, nav, AddSettingsGroup(shared, *nav, "Layout", "look.layout", "look.layoutHelp"));

    // Like the accent, the glass level holds for every theme and snippet, and the engine follows it within a tick.
    controls::StackPanel colour = AddSettingsGroup(shared, *nav, "Colour", "look.colour", "");
    AddAccentRow(shared, nav, colour);
    AddTweakRow(shared, *nav, colour, uirender::GlassChoice(shared.kit));

    hosts->snippets = controls::StackPanel();
    hosts->snippets.Spacing(4);
    controls::StackPanel snippets = AddSettingsGroup(shared, *nav, "Snippets", "look.snippets", "look.snippetsHelp");
    hosts->snippetRow = AddSettingsRow(*nav, snippets, hosts->snippets, {});
    AddOrderRows(shared, *nav, AddSettingsGroup(shared, *nav, "Order", "order.title", ""));
    FillLook(shared, nav, *hosts);
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
