#pragma once
// The Look tab of Ampify's settings page (ui_service_settings_look.cpp): what each of its choices would look like shows
// in a small drawing of the window (LookScene) while the pointer or the keyboard is on it, a click writes it to
// settings.txt, and Undo gives the last one back.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Composition.h>

#include "look_scene.hpp"
#include "ui_service_detail.hpp"

namespace ampify::win::ui_service_detail {

class LookTab : public std::enable_shared_from_this<LookTab> {
public:
    // One thing to choose.
    struct Option {
        std::string name;             // what the scene and screen readers call it
        theme::SettingsChange change;
        std::optional<std::string> theme;  // instead: this theme ("" for none), with what it means for the variant now
        controls::Button button{nullptr};
        xaml::UIElement ring{nullptr};                 // around it while it is the choice
        std::function<void(const theme::Look&)> draw;  // its own picture, drawn again when what it would do changes
        std::function<void()> click;                   // instead of writing `change`
    };
    // Options one of which is chosen at a time, and its index in the settings as they are (past the end for none).
    struct Question {
        std::vector<Option> options;
        std::function<std::size_t(const Settings&)> chosen;
    };

    // `themeChanged` runs once another theme is written, for what the page shows of the theme.
    LookTab(UiService::Shared& shared, std::function<void()> themeChanged);

    // The scene, the view it shows, what it shows and Undo.
    xaml::FrameworkElement Aside() const { return m_aside; }
    // Puts `aside` and `groups` side by side in a wide page, the scene staying in view as the page scrolls; the scene
    // first and at rest in a narrow one.
    controls::Grid Lay(const xaml::FrameworkElement& groups);

    void Ask(const std::string& id, Question question);
    void Choose(const theme::SettingsChange& change, const std::string& name);
    // settings.txt changed: the rings, the scene and the options' own pictures follow.
    void Refresh();
    // The same when the look came from elsewhere: Windows' mode, the schedule, the command line. Nothing otherwise.
    void RefreshIfMoved();

    // settings.txt with what was clicked and is still to be written.
    Settings Now() const;
    theme::Look LookWith(const theme::SettingsChange& change) const;
    // What LookWith reads the themes with, shared by all who hold it: held for one refresh, never longer (LookReader).
    std::shared_ptr<theme::LookReader> Reading() const;

private:
    void BuildAside();
    xaml::FrameworkElement ViewBar();
    void Connect(Option& option, const std::string& id, std::size_t index);
    bool IsChosen(const std::string& id, std::size_t index) const;
    theme::SettingsChange Meant(const theme::SettingsChange& change, const std::optional<std::string>& theme) const;
    void Preview(const theme::SettingsChange& change, const std::string& name);
    void Rest();
    void ShowTaken();
    void Write();
    void Undo();
    void SayNotSaved(const std::string& error);
    void MarkChoices(const Settings& now);
    void Arrange(double width);
    void Follow();
    void Place();

    UiService::Shared& m_shared;
    std::function<void()> m_themeChanged;
    std::map<std::string, Question> m_questions;
    mutable std::weak_ptr<theme::LookReader> m_reader;
    std::shared_ptr<LookScene> m_scene;
    std::optional<theme::Look> m_current;  // the one in use, as last drawn
    controls::Grid m_aside{nullptr};
    controls::StackPanel m_under{nullptr};  // what stands under the scene, beside it in a narrow page
    controls::TextBlock m_caption{nullptr};
    controls::TextBlock m_problem{nullptr};  // why the last choice was not written
    controls::Button m_undoButton{nullptr};
    controls::Grid m_grid{nullptr};
    xaml::FrameworkElement m_groups{nullptr};
    bool m_wide = false;
    controls::ScrollViewer m_scroller{nullptr};
    winrt::Microsoft::UI::Composition::CompositionPropertySet m_place{nullptr};
    dispatching::DispatcherQueueTimer m_write{nullptr};
    dispatching::DispatcherQueueTimer m_rest{nullptr};
};

// ui_service_settings_look.cpp: a picture that is a button, with the ring of the choice around it and its label under it,
// and a scene as such a picture, in the proportions of the themes' own.
LookTab::Option MakeTile(const std::string& id, const std::string& name, const std::string& label,
                         const xaml::FrameworkElement& picture, bool centred);
std::shared_ptr<LookScene> TileScene();
xaml::FrameworkElement SceneTile(const std::shared_ptr<LookScene>& scene);

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
