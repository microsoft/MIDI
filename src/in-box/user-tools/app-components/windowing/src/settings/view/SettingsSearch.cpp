// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window's title bar: the search box starting over the tabs with its menu (hide the
// search box, the window's options), the search button that takes its place when the box is hidden,
// and Undo and Redo. Typing drops a results list under the box: a count, each result's name with the
// match bold and underlined, its path and value now, and why it was found when the match isn't in
// its name. Pages whose names match come after the settings, with "Page" where a setting shows its
// value, so a page with no settings of its own can still be found. Up and Down pick one, Enter goes
// to it, Esc clears.

#include "pch.h"
#include "SettingsView.h"
#include "SettingsParts.h"
#include "SettingsTitleLayout.h"
#include "SettingsViewText.h"

namespace uiwin = ::winrt::Microsoft::UI::Windowing;
#include "HostWindow.h"

using commandkit::Value;
using settingskit::ui::parts::ThemeBrush;

namespace settingskit::ui
{
    namespace
    {
        constexpr wchar_t TreePane[] = L"settings:tree";

        bool HasPane(_In_opt_ docking::Node const* node, _In_ std::wstring_view pane)
        {
            if (!node)
            {
                return false;
            }

            if (node->isGroup)
            {
                return std::find(node->panes.begin(), node->panes.end(), pane) != node->panes.end();
            }

            return std::any_of(node->children.begin(), node->children.end(), [pane](auto const& child) { return HasPane(child.get(), pane); });
        }

        controls::TextBlock MakeText(_In_ SettingsWindow const& window, _In_ std::wstring const& value, _In_ StylePart part)
        {
            controls::TextBlock block;
            block.Style(window.StyleFor(part));
            block.Text(value);
            return block;
        }

        // Text from a resource with {0} filled in, and where {0} starts in it (npos when the text
        // has no {0}), so the part that matched can be marked.
        std::wstring FormatAt(_In_ std::wstring_view key, _In_ std::wstring const& value, _Out_ size_t& at)
        {
            at = text::Get(key).find(L"{0}");
            return text::Format(key, { value });
        }

        double ButtonWidth(_In_opt_ controls::Button const& button)
        {
            if (!button) { return 0; }
            auto const margin = button.Margin();
            return std::max(static_cast<double>(button.DesiredSize().Width),
                button.MinWidth() + margin.Left + margin.Right);
        }
    }

    _Use_decl_annotations_
    xaml::UIElement SettingsWindow::TitleContentFor(docking::DockWindow const& window)
    {
        if (!HasPane(window.root.get(), TreePane))
        {
            return nullptr;
        }

        m_titleWindow = window.id;
        return MakeTitleBar();
    }

    xaml::UIElement SettingsWindow::MakeTitleBar()
    {
        auto const searched = m_search ? m_search.Text() : winrt::hstring{};
        auto const focused = m_search && m_search.FocusState() != xaml::FocusState::Unfocused;
        auto const selectionStart = m_search ? m_search.SelectionStart() : 0;
        auto const selectionLength = m_search ? m_search.SelectionLength() : 0;
        DetachTitleLayout();
        m_titleLoaded.revoke();
        m_titleUnloaded.revoke();
        m_searchMenuWidth = 0;
        m_searchButtonWidth = 0;
        m_titleBar = controls::Grid();
        parts::SetAutomationId(m_titleBar, L"SettingsTitleBar");
        m_titleBar.ColumnSpacing(2);
        m_titleBar.VerticalAlignment(xaml::VerticalAlignment::Center);

        for (int i = 0; i < 6; i++)
        {
            controls::ColumnDefinition column;
            column.Width(xaml::GridLengthHelper::Auto());
            m_titleBar.ColumnDefinitions().Append(column);
        }

        m_titleBar.ColumnDefinitions().GetAt(0).Width(xaml::GridLengthHelper::FromPixels(0));

        auto searchName = text::Get(L"SearchSettings");
        m_search = controls::TextBox();
        parts::SetAutomationId(m_search, L"SettingsSearchBox");
        m_search.PlaceholderText(searchName);
        m_search.Width(380);
        m_search.MinWidth(0);
        m_search.MinHeight(0);
        m_search.Height(24);
        m_search.FontSize(12);
        m_search.Padding(xaml::ThicknessHelper::FromLengths(8, 2, 6, 2));
        m_search.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetName(m_search, searchName);
        automation::AutomationProperties::SetHelpText(m_search, text::Get(L"SearchHelp"));
        m_search.TextChanged([this](auto&&, auto&&) { OnSearchChanged(); });
        m_search.GotFocus([this](auto&&, auto&&) { ShowResults(!std::wstring(m_search.Text()).empty()); });
        m_search.LostFocus([this, alive = m_titleAlive](auto&& sender, auto&&)
            {
                if (!*alive || sender != m_search) { return; }
                // After a click on a result has been handled.
                Later([this, alive, search = winrt::make_weak(m_search)]
                    {
                        if (!*alive || search.get() != m_search) { return; }
                        if (m_search && m_search.FocusState() == xaml::FocusState::Unfocused)
                        {
                            ShowResults(false);

                            if (m_searchForOnce && std::wstring(m_search.Text()).empty())
                            {
                                m_searchForOnce = false;
                            }
                            UpdateSearchVisibility();
                        }
                    });
            });
        m_search.KeyDown([this](auto&&, input::KeyRoutedEventArgs const& args)
            {
                using winrt::Windows::System::VirtualKey;
                auto key = args.Key();

                if (key == VirtualKey::Escape && !std::wstring(m_search.Text()).empty())
                {
                    m_search.Text(L"");
                    args.Handled(true);
                }
                else if (key == VirtualKey::Enter && !m_found.empty())
                {
                    PickResult(m_picked < 0 ? 0 : static_cast<size_t>(m_picked));
                    args.Handled(true);
                }
                else if ((key == VirtualKey::Down || key == VirtualKey::Up) && !m_found.empty())
                {
                    ShowResults(true);
                    MovePick(key == VirtualKey::Down ? 1 : -1);
                    args.Handled(true);
                }
            });
        controls::Grid::SetColumn(m_search, 1);
        m_titleBar.Children().Append(m_search);

        auto barButton = StyleFor(StylePart::BarButton);

        if (auto menu = MakeSearchMenu(); menu.Items().Size() > 0)
        {
            m_searchMenuButton = parts::IconButton(parts::glyph::More, text::Get(L"SearchBoxOptions"), barButton);
            parts::SetAutomationId(m_searchMenuButton, L"SettingsSearchOptionsButton");
            m_searchMenuButton.Flyout(menu);
            controls::Grid::SetColumn(m_searchMenuButton, 2);
            m_titleBar.Children().Append(m_searchMenuButton);
        }

        m_searchButton = parts::IconButton(parts::glyph::Search, searchName, barButton, [this] { ShowSearchBox(true); });
        parts::SetAutomationId(m_searchButton, L"SettingsSearchButton");
        controls::Grid::SetColumn(m_searchButton, 1);
        m_titleBar.Children().Append(m_searchButton);

        if (m_host.undoName || m_host.redoName)
        {
            m_undo = parts::IconButton(parts::glyph::Undo, text::Get(L"Undo"), barButton, [this] { Run(m_host.undoCommand, {}, commandkit::Source::Button); });
            parts::SetAutomationId(m_undo, parts::CommandAutomationId(m_host.undoCommand, TreePane));
            m_undo.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 0, 0));
            controls::Grid::SetColumn(m_undo, 3);
            m_titleBar.Children().Append(m_undo);
            m_redo = parts::IconButton(parts::glyph::Redo, text::Get(L"Redo"), barButton, [this] { Run(m_host.redoCommand, {}, commandkit::Source::Button); });
            parts::SetAutomationId(m_redo, parts::CommandAutomationId(m_host.redoCommand, TreePane));
            controls::Grid::SetColumn(m_redo, 4);
            m_titleBar.Children().Append(m_redo);
        }

        // The results list, under the box and over the tabs.
        m_resultsPopup = primitives::Popup();
        m_resultsPopup.IsLightDismissEnabled(false);
        controls::Border panel;
        parts::SetAutomationId(panel, L"SettingsSearchResults");
        panel.Width(600);
        panel.Padding(xaml::ThicknessHelper::FromUniformLength(6));
        panel.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(8));
        panel.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
        panel.Background(ThemeBrush(L"SolidBackgroundFillColorQuarternaryBrush"));
        panel.BorderBrush(ThemeBrush(L"SurfaceStrokeColorFlyoutBrush"));
        controls::StackPanel content;

        controls::Grid head;
        head.Padding(xaml::ThicknessHelper::FromLengths(10, 4, 10, 6));
        head.ColumnDefinitions().Append(controls::ColumnDefinition());
        controls::ColumnDefinition right;
        right.Width(xaml::GridLengthHelper::Auto());
        head.ColumnDefinitions().Append(right);
        m_resultCount = MakeText(*this, L"", StylePart::Subtle);
        parts::SetAutomationId(m_resultCount, L"SettingsSearchResultCount");
        head.Children().Append(m_resultCount);
        auto scope = MakeText(*this, text::Get(L"SearchScope"), StylePart::Subtle);
        controls::Grid::SetColumn(scope, 1);
        head.Children().Append(scope);
        content.Children().Append(head);

        m_resultRows = controls::StackPanel();
        controls::ScrollViewer scroll;
        scroll.MaxHeight(420);
        scroll.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        scroll.Content(m_resultRows);
        content.Children().Append(scroll);

        controls::Border foot;
        foot.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 1, 0, 0));
        foot.BorderBrush(ThemeBrush(L"SurfaceStrokeColorFlyoutBrush"));
        foot.Margin(xaml::ThicknessHelper::FromLengths(0, 4, 0, 0));
        foot.Padding(xaml::ThicknessHelper::FromLengths(10, 7, 10, 3));
        foot.Child(MakeText(*this, text::Get(L"SearchKeysHint"), StylePart::Subtle));
        content.Children().Append(foot);

        panel.Child(content);
        m_resultsPopup.Child(panel);
        automation::AutomationProperties::SetName(panel, text::Get(L"SearchResults"));

        m_titleLoaded = m_titleBar.Loaded(winrt::auto_revoke,
            [this, alive = m_titleAlive, restoreFocus = focused, selectionStart, selectionLength](auto const& sender, auto const&) mutable noexcept
            {
                if (!*alive) { return; }
                try
                {
                    if (sender != m_titleBar) { return; }
                    AttachTitleLayout();
                    if (restoreFocus)
                    {
                        m_search.Select(selectionStart, selectionLength);
                        m_search.Focus(xaml::FocusState::Keyboard);
                        restoreFocus = false;
                    }
                }
                CATCH_LOG();
            });
        m_titleUnloaded = m_titleBar.Unloaded(winrt::auto_revoke, [this, alive = m_titleAlive](auto const& sender, auto const&) noexcept
            {
                if (*alive && sender == m_titleBar) { DetachTitleLayout(); }
            });
        if (!searched.empty()) { m_search.Text(searched); }
        UpdateSearchVisibility();
        RefreshUndoButtons();
        return m_titleBar;
    }

    void SettingsWindow::RefreshUndoButtons()
    {
        if (!m_undo)
        {
            return;
        }

        auto undo = m_host.undoName ? m_host.undoName() : std::nullopt;
        auto redo = m_host.redoName ? m_host.redoName() : std::nullopt;
        m_undo.IsEnabled(undo.has_value());
        m_redo.IsEnabled(redo.has_value());
        auto undoText = undo ? text::Format(L"UndoNamed", { *undo }) : text::Get(L"NothingToUndo");
        auto redoText = redo ? text::Format(L"RedoNamed", { *redo }) : text::Get(L"NothingToRedo");
        auto undoKeys = KeysFor(m_host.undoCommand);
        auto redoKeys = KeysFor(m_host.redoCommand);
        controls::ToolTipService::SetToolTip(m_undo, winrt::box_value(undoKeys.empty() ? undoText : text::Format(L"WithKeys", { undoText, undoKeys })));
        controls::ToolTipService::SetToolTip(m_redo, winrt::box_value(redoKeys.empty() ? redoText : text::Format(L"WithKeys", { redoText, redoKeys })));
        automation::AutomationProperties::SetName(m_undo, undoText);
        automation::AutomationProperties::SetName(m_redo, redoText);
    }

    controls::MenuFlyout SettingsWindow::MakeSearchMenu()
    {
        controls::MenuFlyout menu;

        if (!m_host.searchBoxSetting.empty())
        {
            controls::MenuFlyoutItem hide;
            parts::SetAutomationId(hide, parts::CommandAutomationId(m_host.setCommand, TreePane, { m_host.searchBoxSetting }));
            hide.Click([this](auto&&, auto&&)
                {
                    Run(m_host.setCommand, { { m_host.pathParameter, Value(m_host.searchBoxSetting) }, { m_host.valueParameter, Value(!SearchBoxSetting()) } }, commandkit::Source::Mouse);
                });
            menu.Opening([this, hide](auto&&, auto&&)
                {
                    hide.Text(text::Get(SearchBoxSetting() ? L"HideSearchBox" : L"AlwaysShowSearchBox"));
                });
            menu.Items().Append(hide);
        }

        if (!m_host.optionsTab.empty())
        {
            if (menu.Items().Size() > 0)
            {
                menu.Items().Append(controls::MenuFlyoutSeparator());
            }

            controls::MenuFlyoutItem options;
            parts::SetAutomationId(options, L"SettingsSearchWindowOptionsItem");
            options.Text(text::Get(L"WindowOptions"));
            options.Click([this](auto&&, auto&&) { GoTo(m_host.optionsTab, m_host.searchBoxSetting); });
            menu.Items().Append(options);
        }

        return menu;
    }

    void SettingsWindow::AttachTitleLayout()
    {
        DetachTitleLayout();
        auto const parent = media::VisualTreeHelper::GetParent(m_titleBar).try_as<controls::Grid>();
        auto const root = m_titleBar.XamlRoot();
        THROW_HR_IF(E_UNEXPECTED, !parent || !root);
        auto const title = winrt::make_weak(m_titleBar);
        m_titleLayoutChanged = parent.LayoutUpdated(winrt::auto_revoke, [this, alive = m_titleAlive, title, source = winrt::make_weak(parent)](auto const&, auto const&) noexcept
            {
                if (!*alive) { return; }
                try
                {
                    if (title.get() != m_titleBar || !m_titleBar.IsLoaded() ||
                        media::VisualTreeHelper::GetParent(m_titleBar) != source.get()) { return; }
                    UpdateSearchVisibility();
                }
                CATCH_LOG();
            });
        m_titleRootChanged = root.Changed(winrt::auto_revoke, [this, alive = m_titleAlive, title](auto const& sender, auto const&) noexcept
            {
                if (!*alive) { return; }
                try
                {
                    if (title.get() != m_titleBar || !m_titleBar.IsLoaded() || sender != m_titleBar.XamlRoot()) { return; }
                    UpdateSearchVisibility();
                }
                CATCH_LOG();
            });
        UpdateSearchVisibility();
    }

    void SettingsWindow::DetachTitleLayout() noexcept
    {
        m_titleLayoutChanged.revoke();
        m_titleRootChanged.revoke();
        try { if (m_resultsPopup) { m_resultsPopup.IsOpen(false); } }
        CATCH_LOG();
        try
        {
            if (m_titlePresenter)
            {
                auto const current = m_titlePresenter.PreferredMinimumWidth();
                if (current && current.Value() == m_titleMinimumWidth)
                {
                    m_titlePresenter.PreferredMinimumWidth(m_titleMinimumBefore);
                }
            }
        }
        CATCH_LOG();
        m_titlePresenter = nullptr;
        m_titleMinimumBefore = nullptr;
        m_titleMinimumWidth = 0;
    }

    void SettingsWindow::UpdateSearchVisibility()
    {
        if (!m_search || m_fittingTitle)
        {
            return;
        }

        m_fittingTitle = true;
        auto reset = wil::scope_exit([&] { m_fittingTitle = false; });
        auto const menuWidth = ButtonWidth(m_searchMenuButton);
        m_searchMenuWidth = m_searchMenuButton && m_searchMenuButton.Visibility() == xaml::Visibility::Visible ?
            menuWidth : std::max(m_searchMenuWidth, menuWidth);
        auto const buttonWidth = ButtonWidth(m_searchButton);
        m_searchButtonWidth = m_searchButton.Visibility() == xaml::Visibility::Visible ?
            buttonWidth : std::max(m_searchButtonWidth, buttonWidth);
        auto const historyWidth = ButtonWidth(m_undo) + ButtonWidth(m_redo);
        auto const gaps = m_titleBar.ColumnSpacing() * (m_titleBar.ColumnDefinitions().Size() - 1);
        double available = 380 + m_searchMenuWidth;
        double spacer = 0;
        if (auto const root = m_titleBar.XamlRoot(); root && m_titleBar.IsLoaded())
        {
            auto const parent = media::VisualTreeHelper::GetParent(m_titleBar).as<controls::Grid>();
            auto const columns = parent.ColumnDefinitions();
            auto const ownColumn = static_cast<uint32_t>(controls::Grid::GetColumn(m_titleBar));
            auto const padding = parent.Padding();
            auto const border = parent.BorderThickness();
            auto const margin = m_titleBar.Margin();
            auto const width = std::min(parent.ActualWidth(), static_cast<double>(root.Size().Width));
            double leading = padding.Left + border.Left + margin.Left;
            double reserved = leading + padding.Right + border.Right + margin.Right +
                parent.ColumnSpacing() * (columns.Size() - 1);
            for (uint32_t i = 0; i < columns.Size(); ++i)
            {
                auto const column = columns.GetAt(i);
                if (i != ownColumn && column.Width().GridUnitType != xaml::GridUnitType::Star)
                {
                    reserved += column.ActualWidth();
                    if (i < ownColumn) { leading += column.ActualWidth() + parent.ColumnSpacing(); }
                }
            }
            available = std::max(0.0, width - reserved - historyWidth - gaps);
            spacer = std::max(0.0, std::round(0.236 * width) - leading);

            if (auto const host = m_host.dock->Host(m_titleWindow); host && !host->IsMain())
            {
                auto const appWindow = host->AppWindow();
                if (!m_titlePresenter)
                {
                    m_titlePresenter = appWindow.Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
                    THROW_HR_IF(E_UNEXPECTED, !m_titlePresenter);
                    m_titleMinimumBefore = m_titlePresenter.PreferredMinimumWidth();
                }
                auto const currentMinimum = m_titlePresenter.PreferredMinimumWidth();
                if (m_titleMinimumWidth != 0 && (!currentMinimum || currentMinimum.Value() != m_titleMinimumWidth))
                {
                    m_titleMinimumBefore = currentMinimum;
                }
                auto const minimum = static_cast<int32_t>(std::ceil(
                    (reserved + historyWidth + gaps + m_searchMenuWidth + MinimumTitleSearchWidth) * root.RasterizationScale())) +
                    std::max(0, appWindow.Size().Width - appWindow.ClientSize().Width);
                auto const wanted = std::max(minimum, m_titleMinimumBefore ? m_titleMinimumBefore.Value() : 0);
                if (!currentMinimum || currentMinimum.Value() != wanted)
                {
                    m_titlePresenter.PreferredMinimumWidth(wanted);
                }
                m_titleMinimumWidth = wanted;
                auto const size = appWindow.Size();
                if (size.Width < wanted && m_titlePresenter.State() == winrt::Microsoft::UI::Windowing::OverlappedPresenterState::Restored)
                {
                    auto const work = docking::ui::MonitorForWindow(host->Hwnd()).work;
                    auto const at = appWindow.Position();
                    appWindow.MoveAndResize({
                        std::clamp(at.X, work.x, std::max(work.x, work.Right() - wanted)),
                        at.Y, wanted, size.Height });
                }
            }
        }
        auto const active = m_searchForOnce || !m_search.Text().empty() || m_search.FocusState() != xaml::FocusState::Unfocused;
        auto const layout = FitTitleSearch(available, spacer, m_searchMenuWidth, m_searchButtonWidth,
            SearchBoxSetting() || active, active);
        auto const first = m_titleBar.ColumnDefinitions().GetAt(0);
        if (first.Width().Value != layout.spacer) { first.Width(xaml::GridLengthHelper::FromPixels(layout.spacer)); }
        if (m_search.Width() != layout.searchWidth) { m_search.Width(layout.searchWidth); }
        auto visible = [](bool on) { return on ? xaml::Visibility::Visible : xaml::Visibility::Collapsed; };
        if (m_search.Visibility() != visible(layout.showSearch)) { m_search.Visibility(visible(layout.showSearch)); }

        if (m_searchMenuButton)
        {
            if (m_searchMenuButton.Visibility() != visible(layout.showSearch)) { m_searchMenuButton.Visibility(visible(layout.showSearch)); }
        }

        if (m_searchButton.Visibility() != visible(!layout.showSearch)) { m_searchButton.Visibility(visible(!layout.showSearch)); }
        if (m_resultsPopup && m_resultsPopup.IsOpen()) { ShowResults(layout.showSearch); }
    }

    _Use_decl_annotations_
    void SettingsWindow::ShowSearchBox(bool forOnce)
    {
        if (!m_search)
        {
            return;
        }

        m_searchForOnce = forOnce;
        UpdateSearchVisibility();
        Later([this] { m_search.Focus(xaml::FocusState::Keyboard); });
    }

    _Use_decl_annotations_
    void SettingsWindow::ShowResults(bool show)
    {
        if (!m_resultsPopup || !m_search)
        {
            return;
        }

        if (show && m_search.XamlRoot())
        {
            auto const root = m_search.XamlRoot();
            if (m_resultsPopup.XamlRoot() != root)
            {
                m_resultsPopup.IsOpen(false);
                m_resultsPopup.XamlRoot(root);
            }
            auto at = m_search.TransformToVisual(nullptr).TransformPoint({ 0, static_cast<float>(m_search.ActualHeight()) });
            auto const panel = m_resultsPopup.Child().as<controls::Border>();
            PlaceSearchResults(m_resultsPopup, panel, root.Size().Width, at.X, at.Y);
        }

        auto const open = show && m_search.XamlRoot() != nullptr;
        if (m_resultsPopup.IsOpen() != open) { m_resultsPopup.IsOpen(open); }
    }

    _Use_decl_annotations_
    void SettingsWindow::OnSearchChanged(bool announce)
    {
        if (!m_search)
        {
            return;
        }

        auto& catalog = *m_host.catalog;
        auto& store = *m_host.store;
        std::wstring searched(m_search.Text());
        m_found = catalog.SearchAll(searched);
        m_resultRows.Children().Clear();
        bool pagesFound = false;

        // Names a result's row, makes a click on it go where Enter would, and lists it.
        auto addRow = [this](controls::Grid const& row, std::wstring const& spoken, std::wstring const& id, size_t index)
            {
                automation::AutomationProperties::SetName(row, spoken);
                parts::SetAutomationId(row, id);
                row.PointerPressed([this, index](auto&&, input::PointerRoutedEventArgs const& args)
                    {
                        PickResult(index);
                        args.Handled(true);
                    });
                m_resultRows.Children().Append(row);
            };

        for (size_t i = 0; i < m_found.size(); i++)
        {
            controls::Grid row;
            row.ColumnSpacing(14);
            row.RowSpacing(1);
            row.Padding(xaml::ThicknessHelper::FromLengths(10, 7, 10, 7));
            row.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));
            row.BorderThickness(xaml::ThicknessHelper::FromUniformLength(2));
            row.Background(parts::Clear());
            row.ColumnDefinitions().Append(controls::ColumnDefinition());
            controls::ColumnDefinition valueColumn;
            valueColumn.Width(xaml::GridLengthHelper::Auto());
            row.ColumnDefinitions().Append(valueColumn);

            for (int r = 0; r < 3; r++)
            {
                controls::RowDefinition rd;
                rd.Height(xaml::GridLengthHelper::Auto());
                row.RowDefinitions().Append(rd);
            }

            // A page found by its name: its name, "Page" where a setting shows its value, and the
            // page's path, as a setting's row shows the path of the page it's on.
            if (auto page = std::get_if<PageResult>(&m_found[i]))
            {
                pagesFound = true;
                auto const& tab = *page->tab;

                auto name = MakeText(*this, L"", StylePart::Text);
                parts::SetMarked(name, tab.title, page->start, page->length);
                row.Children().Append(name);

                auto kind = MakeText(*this, text::Get(L"PageResult"), StylePart::Subtle);
                controls::Grid::SetColumn(kind, 1);
                controls::Grid::SetRowSpan(kind, 2);
                row.Children().Append(kind);

                auto pagePath = catalog.PathOf(tab);
                auto path = MakeText(*this, pagePath, StylePart::Subtle);
                path.FontSize(11);
                controls::Grid::SetRow(path, 1);
                row.Children().Append(path);

                addRow(row, text::Format(L"ResultPage", { tab.title, pagePath }), parts::AutomationId(L"SettingsSearchPageResult", { tab.id }), i);
                continue;
            }

            auto const& result = std::get<SearchResult>(m_found[i]);
            auto const& s = *result.setting;

            auto name = MakeText(*this, L"", StylePart::Text);
            parts::SetMarked(name, s.label, result.match == SearchResult::Match::Name ? result.start : std::wstring::npos, result.length);
            row.Children().Append(name);

            auto described = Describe(s, store.Get(s.id));
            auto value = MakeText(*this, described, StylePart::Subtle);
            controls::Grid::SetColumn(value, 1);
            controls::Grid::SetRowSpan(value, 2);
            row.Children().Append(value);

            auto tab = catalog.FindTab(s.tab);
            auto tabPath = tab ? catalog.PathOf(*tab) : std::wstring{};
            auto path = MakeText(*this, tabPath, StylePart::Subtle);
            path.FontSize(11);
            controls::Grid::SetRow(path, 1);
            row.Children().Append(path);

            std::wstring spoken;

            // Why it's listed, when the match isn't in the name.
            if (result.match != SearchResult::Match::Name)
            {
                auto why = MakeText(*this, L"", StylePart::Subtle);
                why.FontSize(11);
                why.Foreground(ThemeBrush(L"TextFillColorTertiaryBrush"));
                why.TextWrapping(xaml::TextWrapping::Wrap);
                why.TextTrimming(xaml::TextTrimming::None);
                std::wstring shown = result.matched;
                size_t start = result.start;
                size_t at = std::wstring::npos;
                std::wstring whyText;

                if (result.match == SearchResult::Match::Description)
                {
                    // A few words either side of the match.
                    size_t from = result.start > 40 ? result.matched.rfind(L' ', result.start - 30) : 0;
                    from = from == std::wstring::npos ? 0 : from;
                    size_t to = result.matched.find(L' ', std::min(result.matched.size(), result.start + result.length + 30));
                    to = to == std::wstring::npos ? result.matched.size() : to;
                    shown = (from > 0 ? L"\u2026" : L"") + result.matched.substr(from > 0 ? from + 1 : 0, to - (from > 0 ? from + 1 : 0)) + (to < result.matched.size() ? L"\u2026" : L"");
                    start = result.start - (from > 0 ? from + 1 : 0) + (from > 0 ? 1 : 0);
                    whyText = FormatAt(L"WhyDescription", shown, at);
                }
                else if (result.match == SearchResult::Match::Keyword)
                {
                    for (auto const& other : s.keywords)
                    {
                        if (other != result.matched)
                        {
                            shown = text::Format(L"ListJoin", { shown, other });
                        }
                    }

                    whyText = FormatAt(L"WhyKeyword", shown, at);
                }
                else
                {
                    whyText = FormatAt(L"WhyChoice", shown, at);
                }

                parts::SetMarked(why, whyText, at == std::wstring::npos ? std::wstring::npos : at + start, result.length);
                controls::Grid::SetRow(why, 2);
                controls::Grid::SetColumnSpan(why, 2);
                row.Children().Append(why);
                spoken = text::Format(L"ResultNameWhy", { s.label, tabPath, described, whyText });
            }
            else
            {
                spoken = text::Format(L"ResultName", { s.label, tabPath, described });
            }

            addRow(row, spoken, parts::AutomationId(L"SettingsSearchResult", { s.id }), i);
        }

        bool searching = !searched.empty();
        m_picked = m_found.empty() ? -1 : 0;
        MarkPicked();

        // Counted as settings, or as results when a page is among them.
        auto count = m_found.empty() ? text::Get(L"NoSettingsFound")
            : pagesFound ? text::FormatCount(L"ResultCountOne", L"ResultCountMany", m_found.size())
            : text::FormatCount(L"SettingCountOne", L"SettingCountMany", m_found.size());
        m_resultCount.Text(count);
        ShowResults(searching && m_search.FocusState() != xaml::FocusState::Unfocused);

        if (searching && announce)
        {
            m_host.dock->Announce(m_found.empty() ? count
                : pagesFound ? text::FormatCount(L"ResultsFoundOne", L"ResultsFoundMany", m_found.size())
                : text::FormatCount(L"SettingsFoundOne", L"SettingsFoundMany", m_found.size()));
        }

        FillTree();
        UpdateSearchVisibility();
    }

    _Use_decl_annotations_
    void SettingsWindow::MovePick(int step)
    {
        if (m_found.empty())
        {
            return;
        }

        int count = static_cast<int>(m_found.size());
        m_picked = m_picked < 0 ? 0 : std::clamp(m_picked + step, 0, count - 1);
        MarkPicked();

        if (auto row = m_resultRows.Children().GetAt(static_cast<uint32_t>(m_picked)).try_as<xaml::FrameworkElement>())
        {
            row.StartBringIntoView();
            m_host.dock->Announce(automation::AutomationProperties::GetName(row).c_str());
        }
    }

    void SettingsWindow::MarkPicked()
    {
        if (!m_resultRows)
        {
            return;
        }

        for (uint32_t i = 0; i < m_resultRows.Children().Size(); i++)
        {
            auto row = m_resultRows.Children().GetAt(i).as<controls::Grid>();
            bool picked = static_cast<int>(i) == m_picked;
            row.Background(picked ? parts::AccentSoft() : parts::Clear());
            row.BorderBrush(picked ? ThemeBrush(L"FocusStrokeColorOuterBrush") : parts::Clear());
        }
    }

    _Use_decl_annotations_
    void SettingsWindow::PickResult(size_t index)
    {
        if (index >= m_found.size())
        {
            return;
        }

        ShowResults(false);
        auto target = TargetOf(m_found[index]);
        GoTo(target.tab, target.setting);
    }
}
