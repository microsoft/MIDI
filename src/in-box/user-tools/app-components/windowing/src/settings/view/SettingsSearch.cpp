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
// its name. Up and Down pick one, Enter goes to it, Esc clears.

#include "pch.h"
#include "SettingsView.h"
#include "SettingsParts.h"
#include "SettingsViewText.h"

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
    }

    _Use_decl_annotations_
    xaml::UIElement SettingsWindow::TitleContentFor(docking::DockWindow const& window)
    {
        if (!HasPane(window.root.get(), TreePane))
        {
            return nullptr;
        }

        return MakeTitleBar();
    }

    xaml::UIElement SettingsWindow::MakeTitleBar()
    {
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

        // The window's name takes about 100 epx; the box starts where the tabs do.
        double treeWidth = std::round(0.236 * m_host.width);
        m_titleBar.ColumnDefinitions().GetAt(0).Width(xaml::GridLengthHelper::FromPixels(treeWidth - 112));

        auto searchName = text::Get(L"SearchSettings");
        m_search = controls::TextBox();
        parts::SetAutomationId(m_search, L"SettingsSearchBox");
        m_search.PlaceholderText(searchName);
        m_search.Width(380);
        m_search.MinHeight(0);
        m_search.Height(24);
        m_search.FontSize(12);
        m_search.Padding(xaml::ThicknessHelper::FromLengths(8, 2, 6, 2));
        m_search.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetName(m_search, searchName);
        automation::AutomationProperties::SetHelpText(m_search, text::Get(L"SearchHelp"));
        m_search.TextChanged([this](auto&&, auto&&) { OnSearchChanged(); });
        m_search.GotFocus([this](auto&&, auto&&) { ShowResults(!std::wstring(m_search.Text()).empty()); });
        m_search.LostFocus([this](auto&&, auto&&)
            {
                // After a click on a result has been handled.
                Later([this]
                    {
                        if (m_search && m_search.FocusState() == xaml::FocusState::Unfocused)
                        {
                            ShowResults(false);

                            if (m_searchForOnce && std::wstring(m_search.Text()).empty())
                            {
                                m_searchForOnce = false;
                                UpdateSearchVisibility();
                            }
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

    void SettingsWindow::UpdateSearchVisibility()
    {
        if (!m_search)
        {
            return;
        }

        bool shown = SearchBoxSetting() || m_searchForOnce || !std::wstring(m_search.Text()).empty();
        auto visible = [](bool on) { return on ? xaml::Visibility::Visible : xaml::Visibility::Collapsed; };
        m_search.Visibility(visible(shown));

        if (m_searchMenuButton)
        {
            m_searchMenuButton.Visibility(visible(shown));
        }

        m_searchButton.Visibility(visible(!shown));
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
            m_resultsPopup.XamlRoot(m_search.XamlRoot());
            auto at = m_search.TransformToVisual(nullptr).TransformPoint({ 0, static_cast<float>(m_search.ActualHeight()) });
            m_resultsPopup.HorizontalOffset(at.X);
            m_resultsPopup.VerticalOffset(at.Y + 4);
        }

        m_resultsPopup.IsOpen(show && m_search.XamlRoot() != nullptr);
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
        m_found = catalog.Search(searched);
        m_resultRows.Children().Clear();

        for (size_t i = 0; i < m_found.size(); i++)
        {
            auto const& result = m_found[i];
            auto const& s = *result.setting;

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

            automation::AutomationProperties::SetName(row, spoken);
            parts::SetAutomationId(row, parts::AutomationId(L"SettingsSearchResult", { s.id }));
            row.PointerPressed([this, i](auto&&, input::PointerRoutedEventArgs const& args)
                {
                    PickResult(i);
                    args.Handled(true);
                });
            m_resultRows.Children().Append(row);
        }

        bool searching = !searched.empty();
        m_picked = m_found.empty() ? -1 : 0;
        MarkPicked();
        auto count = m_found.empty() ? text::Get(L"NoSettingsFound") : text::FormatCount(L"SettingCountOne", L"SettingCountMany", m_found.size());
        m_resultCount.Text(count);
        ShowResults(searching && m_search.FocusState() != xaml::FocusState::Unfocused);

        if (searching && announce)
        {
            m_host.dock->Announce(m_found.empty() ? count : text::FormatCount(L"SettingsFoundOne", L"SettingsFoundMany", m_found.size()));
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
        auto setting = m_found[index].setting;
        GoTo(setting->tab, setting->id);
    }
}
