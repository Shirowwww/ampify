#include "worker.hpp"

#include <vector>

#include "accent.hpp"
#include "files.hpp"
#include "glass.hpp"
#include "layout.hpp"
#include "library.hpp"
#include "snippets.hpp"
#include "theme_settings.hpp"
#include "../base/settings_catalog.hpp"
#include "../base/shared_file.hpp"
#include "../base/text_util.hpp"

namespace ampify::theme {

namespace {

// sidebar.json and home.json as one set of rules; null when neither file exists.
std::shared_ptr<const Theme> LoadLayout(const std::optional<std::string>& sidebar, const std::optional<std::string>& home) {
    if (!sidebar && !home) return nullptr;
    auto layout = std::make_shared<Theme>();
    layout->id = "layout";
    layout->name = "layout";
    layout->usable = true;
    for (auto [text, kind] : {std::pair{&sidebar, LayoutKind::Sidebar}, std::pair{&home, LayoutKind::Home}}) {
        if (!*text) continue;
        std::vector<std::string> problems;
        std::optional<LayoutConfig> config = ParseLayout(**text, problems);
        for (const std::string& problem : problems) layout->problems.push_back(std::string(LayoutFileName(kind)) + " : " + problem);
        if (config) AddLayoutRules(*config, kind, *layout);
    }
    return layout;
}

// True when this user.css uses the artwork's colours: var(--art-1) and the others, or those of the page on screen,
// var(--page-art-1)...
bool NamesArtwork(const std::optional<std::string>& css) {
    return css && (css->find("--art-") != std::string::npos || css->find("--page-art-") != std::string::npos);
}

}  // namespace

std::optional<std::set<std::string>> ParseAllowedKeys(const std::optional<std::string>& text) {
    if (!text) return std::nullopt;
    std::set<std::string> keys;
    size_t start = 0;
    while (start < text->size()) {
        size_t end = text->find('\n', start);
        if (end == std::string::npos) end = text->size();
        std::string line = text->substr(start, end - start);
        start = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line[0] != '#') keys.insert(line);
    }
    return keys;
}

ThemeWorker::ThemeWorker(std::filesystem::path kit) : m_kit(std::move(kit)) {}

LoadInputs ThemeWorker::ReadInputs(const Settings& settings, const ThemeSettings& wanted, int minute) {
    const std::filesystem::path themeFolder = m_kit / "themes" / Utf8ToPath(wanted.active);
    std::vector<std::string> schemes;
    std::string defaultScheme;
    bool themeArtworkAccent = false;
    if (!wanted.active.empty()) {
        FolderFiles files(themeFolder);
        schemes = ReadSchemes(files);
        defaultScheme = ReadDefaultScheme(files);
        themeArtworkAccent = ReadsArtworkAccent(files);
    }
    m_scheme = ChooseScheme(wanted.scheme, wanted.schedule, schemes, {m_systemDark, minute}, defaultScheme);

    LoadInputs inputs;
    inputs.active = wanted.active;
    inputs.scheme = m_scheme.scheme;
    inputs.parts = wanted.parts;
    // theme.accent = artwork: the colour follows the song; the theme reloads only when that colour changes.
    // A theme may start on the artwork's accent too ("accent": "artwork" in its manifest) until the user picks one.
    const bool artworkAccent = IsArtworkAccent(wanted.accent) || (wanted.accent.empty() && themeArtworkAccent);
    inputs.accentFromArtwork = artworkAccent;
    inputs.accent = artworkAccent ? ArtworkAccent(m_artwork) : ParseAccent(wanted.accent);
    inputs.glass = GlassLevelOf(wanted.glass);
    inputs.values = ReadThemeValues(settings, wanted.active);
    inputs.playbar = ChoiceOf(settings, kPlaybarKey);
    inputs.songRoom = ChoiceOf(settings, kSongRoomKey);
    inputs.topbar = ChoiceOf(settings, kTopbarKey);
    inputs.panelGap = ChoiceOf(settings, kPanelGapKey);
    inputs.panelCorners = ChoiceOf(settings, kPanelCornersKey);
    const std::filesystem::path snippetRoot = m_kit / "snippets";
    bool usesArtwork = false;
    const auto readCss = [&](const std::filesystem::path& folder) {
        const std::optional<std::string> css = ReadWholeFile(folder / "user.css");
        if (!css && !IsMissing(folder / "user.css")) inputs.heldFiles++;
        usesArtwork = usesArtwork || NamesArtwork(css);
    };
    if (!wanted.active.empty()) readCss(themeFolder);
    const std::vector<std::string> snippets =
        m_highContrast ? std::vector<std::string>{} : EnabledSnippets(settings, ListSnippetFolders(snippetRoot));
    for (const std::string& id : snippets) {
        inputs.snippets.push_back({id, ReadSnippetValues(settings, id)});
        readCss(snippetRoot / Utf8ToPath(id));
    }
    if (usesArtwork) inputs.artwork = m_artwork;
    inputs.sidebar = ReadWholeFile(m_kit / LayoutFileName(LayoutKind::Sidebar));
    inputs.home = ReadWholeFile(m_kit / LayoutFileName(LayoutKind::Home));
    inputs.allowedKeys = ParseAllowedKeys(ReadWholeFile(m_kit / "resource-keys.txt"));
    if (wanted.liveReload) {
        if (!wanted.active.empty()) inputs.signatures.push_back(FolderSignature(themeFolder));
        for (const LoadInputs::Snippet& snippet : inputs.snippets) {
            inputs.signatures.push_back(FolderSignature(snippetRoot / Utf8ToPath(snippet.id)));
        }
    }
    return inputs;
}

SessionRequest ThemeWorker::Load(const LoadInputs& inputs) const {
    SessionRequest request;
    request.generation = m_request.generation + 1;
    request.themeId = inputs.active;
    request.schemeReason = m_scheme.reason;
    request.glass = inputs.glass;

    LoadOptions options;
    options.scheme = inputs.scheme;
    options.parts = inputs.parts;
    options.allowedKeys = inputs.allowedKeys ? &*inputs.allowedKeys : nullptr;
    options.settings = inputs.values;
    options.artwork = inputs.artwork;
    options.accent = inputs.accent;
    options.accentFromArtwork = inputs.accentFromArtwork;
    options.glass = inputs.glass;
    options.playbar = inputs.playbar;
    options.songRoom = inputs.songRoom;
    options.topbar = inputs.topbar;
    options.panelGap = inputs.panelGap;
    options.panelCorners = inputs.panelCorners;

    if (!inputs.active.empty()) {
        const std::filesystem::path folder = m_kit / "themes" / Utf8ToPath(inputs.active);
        FolderFiles files(folder);
        Theme theme = LoadTheme(inputs.active, GenericPathToUtf8(folder), files, options);
        for (const std::string& problem : m_scheme.problems) theme.problems.push_back(problem);
        request.theme = std::make_shared<const Theme>(std::move(theme));
    } else if (inputs.accent) {
        // No theme, but an accent: Apple Music's look in that accent.
        request.themeId = kAccentOnlyId;
        request.theme = std::make_shared<const Theme>(LoadAccentOnly(options));
    }

    const Theme* base = request.theme && request.theme->usable ? request.theme.get() : nullptr;
    if (std::optional<Theme> layout = LoadPlaybarLayout(base, options)) {
        request.snippets.push_back(std::make_shared<const Theme>(std::move(*layout)));
    }
    for (const LoadInputs::Snippet& snippet : inputs.snippets) {
        const std::filesystem::path folder = m_kit / "snippets" / Utf8ToPath(snippet.id);
        FolderFiles files(folder);
        LoadOptions snippetOptions = options;
        snippetOptions.settings = snippet.values;
        Theme loaded = LoadSnippet(snippet.id, GenericPathToUtf8(folder), files, base, snippetOptions);
        request.snippets.push_back(std::make_shared<const Theme>(std::move(loaded)));
    }
    request.layout = LoadLayout(inputs.sidebar, inputs.home);
    return request;
}

// What is on screen stays while another program holds a user.css it came from: read then, it would lose its rules.
bool ThemeWorker::KeepsLoaded(const LoadInputs& inputs) const {
    if (!m_loaded || inputs.heldFiles <= m_loaded->heldFiles) return false;
    LoadInputs readable = inputs;
    readable.heldFiles = m_loaded->heldFiles;
    readable.artwork = m_loaded->artwork;  // named in that file, perhaps
    readable.signatures = m_loaded->signatures;
    return readable == *m_loaded;
}

SessionRequest ThemeWorker::Tick(const Settings& settings, int minute) {
    ThemeSettings wanted = ReadThemeSettings(settings);
    if (m_highContrast) {
        wanted.active.clear();
        wanted.accent.clear();
    }
    LoadInputs inputs = ReadInputs(settings, wanted, minute);
    m_filesHeld = inputs.heldFiles > 0;
    if (!KeepsLoaded(inputs) && (!m_loaded || inputs != *m_loaded)) {
        LoadInputs withoutArtwork = inputs;
        withoutArtwork.artwork = m_loaded ? m_loaded->artwork : withoutArtwork.artwork;
        const bool artworkOnly = m_loaded && withoutArtwork == *m_loaded;
        m_request = Load(inputs);
        m_request.artworkOnly = artworkOnly;
        m_loaded = std::move(inputs);
    }
    m_request.inspect = wanted.inspect;
    return m_request;
}

}  // namespace ampify::theme
