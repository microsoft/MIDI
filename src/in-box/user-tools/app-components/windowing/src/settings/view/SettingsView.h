// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window: a floating, nonmodal window from the docking library, with a tree of the
// catalog's areas on the left and the picked area's tabs in one pane group on the right. Every tab
// is a pane (settings:<tab id>), so it can be torn off and docked anywhere. The window's title bar
// holds the search box (or a search button when space or the app's setting hides the box), and
// optional Undo and Redo buttons.
//
// A tab's page shows its path with the tab's name in bold, Reset tab, and a row for each setting:
// the label, the control, Changed in words with a button that resets it, and the description under
// the control. Narrow pages (a tab docked in a side column) put the label above the control.
//
// Changes apply as they're made, through the app's set and reset commands, so each one is a step on
// the app's undo stack. Sliders are heard while they move and make one step when they're let go,
// or half a second after the last arrow key.
//
// The app supplies the catalog, the store, its commands, and anything it draws itself (a tab with
// Tab::custom set, or a pane of its own for a tab) through SettingsHost.
//
// WinUI 3 controls built in code. The text is in Strings\en-US\SettingsView.resw, read through
// CommandKit's strings layer (Strings.h) with the map name SettingsView.

#pragma once

#include <sal.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>

#include "CommandRegistry.h"
#include "DockManager.h"
#include "SettingsCatalog.h"
#include "SettingsStore.h"
#include "Value.h"

namespace settingskit::ui
{
    class SettingsPage;
    class SettingsWindow;

    // The parts of the window that take a style. Each has a built-in style; the app can give its
    // own (SettingsHost::style).
    enum class StylePart
    {
        Text,      // TextBlock: labels, values, and a tab's path
        Subtle,    // TextBlock: descriptions, hints, and counts
        Heading,   // TextBlock: a group's heading inside a tab
        Card,      // Border: a tab's note
        BarButton, // Button: the title bar's icon buttons and a row's reset button
    };

    // A tab the app draws itself (Tab::custom isn't empty). The page asks the host for one the first
    // time it's shown, and keeps it for as long as the page lives.
    class CustomTab
    {
    public:
        virtual ~CustomTab() = default;

        // Adds the tab's content to the page's Body(), under the header. Runs each time the page is
        // built, so again after SettingsPage::Rebuild.
        virtual void Build() = 0;

        // Whether the header shows Reset tab.
        virtual bool ShowsResetTab() const { return true; }

        // A setting changed. Runs before the page refreshes its rows.
        virtual void SettingChanged(_In_ std::wstring const& /*id*/) {}

        // The page is about to mark a setting. A tab that shows some of its settings at a time shows
        // the part with this one, so its row is there to mark.
        virtual void Highlight(_In_ std::wstring const& /*setting*/) {}
    };

    // What the window needs from the app.
    struct SettingsHost
    {
        // Required.
        docking::ui::DockManager* dock = nullptr;
        Catalog const* catalog = nullptr;
        Store* store = nullptr;
        commandkit::CommandRegistry* commands = nullptr;

        // Runs a command for a button or a menu item. Empty: commands->Start.
        std::function<void(std::wstring const& id, commandkit::Record args, commandkit::Source source)> run;

        // Runs work on the UI thread after the event being handled. Empty: the thread's dispatcher
        // queue at low priority, or now when there's none.
        std::function<void(std::function<void()> work)> later;

        // What Undo and Redo would do ("Change Grid size"), or nothing, for the title bar's buttons.
        // Empty: the title bar has no Undo and Redo.
        std::function<std::optional<std::wstring>()> undoName;
        std::function<std::optional<std::wstring>()> redoName;

        // The pane a tab is shown in, by the tab's id. Empty: settings:<tab id>.
        std::function<docking::PaneId(std::wstring const& tab)> paneFor;

        // The content of a tab's pane when the app shows it with content of its own (its keyboard
        // shortcuts, say); null to have the window draw the tab. Optional.
        std::function<winrt::Microsoft::UI::Xaml::UIElement(Tab const& tab)> makePane;

        // The app's own drawing for a tab with Tab::custom set; null to show the tab's settings as
        // a list. Optional.
        std::function<std::shared_ptr<CustomTab>(SettingsPage& page)> makeCustomTab;

        // The style for one of the window's parts; null for the built-in one. Optional.
        std::function<winrt::Microsoft::UI::Xaml::Style(StylePart part)> style;

        // Called once for each number box a settings row makes, after the page sets its range,
        // steps, spin buttons and validation, and before the row gives it a value, a name or its
        // change handler. For an app's own control conventions, such as where the spin buttons
        // show. Don't change the box's value or range, or replace it. Empty: the page's own setup.
        std::function<void(winrt::Microsoft::UI::Xaml::Controls::NumberBox const& box)> configureNumberBox;

        // The commands that change settings, and the names of their parameters. setCommand takes
        // the path and the value; resetCommand takes the path, or the tab.
        std::wstring setCommand = L"settings.set";
        std::wstring resetCommand = L"settings.reset";
        std::wstring pathParameter = L"Path";
        std::wstring valueParameter = L"Value";
        std::wstring tabParameter = L"Tab";
        std::wstring undoCommand = L"edit.undo";
        std::wstring redoCommand = L"edit.redo";

        // The switch setting that shows the search box; while it's off, a search button takes the
        // box's place. Empty: the box always shows.
        std::wstring searchBoxSetting;

        // The tab the search box's menu goes to with "Settings window options". Empty: no such item.
        std::wstring optionsTab;

        // The area shown the first time the window opens. Empty: the catalog's first area.
        std::wstring firstArea;

        // The window's name. Empty: "Settings".
        std::wstring title;

        // The window's size in epx when it opens, centered over the main window. Floating it from a
        // dock uses this size too, until it has a last floating place to go back to.
        double width = 1000;
        double height = 680;
    };

    class SettingsWindow
    {
    public:
        explicit SettingsWindow(_In_ SettingsHost host);
        ~SettingsWindow();

        SettingsWindow(SettingsWindow const&) = delete;
        SettingsWindow& operator=(SettingsWindow const&) = delete;

        // The tree's pane and one pane per tab. Call before the dock manager starts, so saved
        // layouts find them.
        void RegisterPanes();

        // The title bar content (DockOptions::floatingTitleContent) for the floating window that
        // holds the tree; null for any other window.
        winrt::Microsoft::UI::Xaml::UIElement TitleContentFor(_In_ docking::DockWindow const& window);

        // Opens the window (or brings it forward) at a tab, a setting, or a search. A tab or a
        // setting can be an id or a shown path. With none given while the window has the keys, it
        // closes.
        void Open(_In_ std::wstring const& tab, _In_ std::wstring const& setting, _In_ std::wstring const& search);

        bool IsOpen() const;

        // A setting changed (by anyone): what shows it refreshes.
        void SettingChanged(_In_ std::wstring const& id);

        // What Undo and Redo would do changed.
        void RefreshUndoButtons();

        // What some tabs show changed outside the settings (the devices a tab lists, say): the
        // pages of the tabs whose ids start with prefix are built again, after the event being
        // handled.
        void RebuildPages(_In_ std::wstring const& prefix);

        // The pane a tab is shown in, by the tab's id.
        docking::PaneId PaneFor(_In_ std::wstring const& tab) const;

        SettingsHost const& Host() const noexcept { return m_host; }

        // For pages and custom tabs: the host's helpers, with their fallbacks.
        void Run(_In_ std::wstring const& id, _In_ commandkit::Record args, _In_ commandkit::Source source) const;
        void Later(_In_ std::function<void()> work) const;
        std::wstring KeysFor(_In_ std::wstring const& id) const;
        winrt::Microsoft::UI::Xaml::Style StyleFor(_In_ StylePart part) const;
        std::wstring Title() const;

    private:
        SettingsHost m_host;
        std::wstring m_area;
        std::map<std::wstring, std::shared_ptr<SettingsPage>> m_pages; // by tab id
        std::set<docking::PaneId> m_tabPanes;                          // every tab's pane

        // The tree pane's content (SettingsTree.cpp).
        winrt::Microsoft::UI::Xaml::Controls::Grid m_treeRoot{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TreeView m_tree{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_treeHeading{ nullptr }; // "Areas with results", during a search

        // The title bar's content (SettingsSearch.cpp): the search box and its menu, the search
        // button that takes its place when it's hidden, and Undo and Redo. Results drop down under
        // the box, over the tabs.
        winrt::Microsoft::UI::Xaml::Controls::Grid m_titleBar{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox m_search{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_searchButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_searchMenuButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_undo{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_redo{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Primitives::Popup m_resultsPopup{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_resultRows{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_resultCount{ nullptr };
        std::vector<Found> m_found;   // settings, then pages found by name
        int m_picked = -1;            // the result Enter goes to
        bool m_searchForOnce = false; // shown by the search button while the setting hides it
        bool m_selecting = false;
        bool m_resultsQueued = false;
        std::shared_ptr<bool> m_titleAlive = std::make_shared<bool>(true);
        bool m_fittingTitle = false;
        double m_searchMenuWidth{};
        double m_searchButtonWidth{};
        docking::WindowId m_titleWindow{ docking::NoWindow };
        winrt::Microsoft::UI::Windowing::OverlappedPresenter m_titlePresenter{ nullptr };
        winrt::Windows::Foundation::IReference<int32_t> m_titleMinimumBefore{ nullptr };
        int32_t m_titleMinimumWidth{};
        winrt::Microsoft::UI::Xaml::FrameworkElement::Loaded_revoker m_titleLoaded;
        winrt::Microsoft::UI::Xaml::FrameworkElement::Unloaded_revoker m_titleUnloaded;
        winrt::Microsoft::UI::Xaml::FrameworkElement::LayoutUpdated_revoker m_titleLayoutChanged;
        winrt::Microsoft::UI::Xaml::XamlRoot::Changed_revoker m_titleRootChanged;

        bool IsTabPane(_In_ docking::PaneId const& pane) const;
        docking::NodeId FindTabGroup(_In_ docking::Layout const& layout) const;
        docking::Placement CenteredOverMain() const;
        bool SearchBoxSetting() const;

        winrt::Microsoft::UI::Xaml::UIElement MakeTree();
        winrt::Microsoft::UI::Xaml::UIElement MakeTitleBar();
        void FillTree();
        void OnTreePicked(_In_ winrt::Windows::Foundation::IInspectable const& item);
        void ShowArea(_In_ std::wstring const& area, _In_ std::wstring const& tab = {});
        void GoTo(_In_ std::wstring const& tab, _In_ std::wstring const& setting);
        void MakeWindow();
        std::optional<docking::WindowId> Window() const;
        docking::NodeId TabGroup() const;

        // Search (SettingsSearch.cpp).
        void OnSearchChanged(_In_ bool announce = true);
        void ShowSearchBox(_In_ bool forOnce);
        void UpdateSearchVisibility();
        void AttachTitleLayout();
        void DetachTitleLayout() noexcept;
        winrt::Microsoft::UI::Xaml::Controls::MenuFlyout MakeSearchMenu();
        void PickResult(_In_ size_t index);
        void ShowResults(_In_ bool show);
        void MovePick(_In_ int step);
        void MarkPicked();
    };

    // One tab's page: its path and Reset tab, then a row for each setting, what the tab will hold
    // (its note), or the app's own drawing (CustomTab).
    class SettingsPage : public std::enable_shared_from_this<SettingsPage>
    {
    public:
        // One setting's row.
        struct Row
        {
            Setting const* setting = nullptr;
            winrt::Microsoft::UI::Xaml::FrameworkElement element{ nullptr };       // the whole row, for the highlight
            winrt::Microsoft::UI::Xaml::Controls::Control focusTarget{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::Grid layout{ nullptr };          // label column and control column, or stacked when narrow
            winrt::Microsoft::UI::Xaml::FrameworkElement control{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::Border changedBar{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::Grid changedPill{ nullptr };     // Changed, in words
            winrt::Microsoft::UI::Xaml::FrameworkElement label{ nullptr };
            winrt::Microsoft::UI::Xaml::FrameworkElement extra{ nullptr };         // not used yet, Changed, reset
            winrt::Microsoft::UI::Xaml::FrameworkElement description{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::Button reset{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::TextBlock error{ nullptr };      // why the last change was refused
            std::function<void()> refresh;                                         // shows the value now
        };

        SettingsPage(_In_ SettingsWindow& window, _In_ Tab const& tab);

        winrt::Microsoft::UI::Xaml::UIElement MakeRoot();

        // Puts focus on a setting's control and marks it until focus leaves.
        void Highlight(_In_ std::wstring const& setting);

        void SettingChanged(_In_ std::wstring const& id);

        // Builds the page again.
        void Rebuild();

        // For custom tabs.
        SettingsWindow& Window() const noexcept { return m_window; }
        Tab const& GetTab() const noexcept { return m_tab; }
        winrt::Microsoft::UI::Xaml::Controls::StackPanel Body() const noexcept { return m_body; }

        // Makes a row for a setting and keeps it with the page's rows, so it shows changes to the
        // setting. compact: the control alone, for a table the tab lays out itself; the row's
        // element is the control. The tab adds the row's element where it goes. The reference is
        // good until another row is added or rows are removed.
        Row& AddRow(_In_ Setting const& setting, _In_ bool compact = false);

        // Forgets the rows that match. The tab removes their elements itself.
        void RemoveRows(_In_ std::function<bool(Row const&)> const& match);

        // Shows a row's value now, and whether it's changed from the default.
        void RefreshRow(_In_ Row& row);

        // The page is setting its controls itself, so their change events aren't the user's.
        bool IsUpdating() const noexcept { return m_updating; }

    private:
        SettingsWindow& m_window;
        Tab const& m_tab;
        std::shared_ptr<CustomTab> m_custom;
        bool m_customAsked = false;
        std::vector<Row> m_rows;
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_body{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_resetTab{ nullptr };
        bool m_updating = false;
        bool m_narrow = false;
        bool m_dragging = false; // a slider's thumb is held

        // A slider drag or arrow presses: heard live, one undo step at the end.
        std::wstring m_previewing;
        commandkit::Value m_previewFrom;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_previewTimer{ nullptr };

        Catalog const& GetCatalog() const noexcept;
        Store& GetStore() const noexcept;
        winrt::Microsoft::UI::Xaml::Controls::TextBlock Text(_In_ std::wstring const& value, _In_ StylePart part) const;
        void Build();
        Row MakeRow(_In_ Setting const& setting, _In_ bool compact);
        winrt::Microsoft::UI::Xaml::FrameworkElement MakeControl(_Inout_ Row& row);
        void Set(_In_ Setting const& setting, _In_ commandkit::Value value);
        void BeginPreview(_In_ Setting const& setting);
        void Preview(_In_ Setting const& setting, _In_ commandkit::Value const& value);
        void CommitPreview();
        void RefreshResetTab();
        void ApplyNarrow(_In_ bool narrow);
        void ApplyNarrow(_Inout_ Row& row);
    };

    // The installed font families, sorted, for font lists.
    std::vector<std::wstring> const& InstalledFonts();
}
