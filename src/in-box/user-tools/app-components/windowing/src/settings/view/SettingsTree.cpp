// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window's tree: one row per area with its icon and title, the picked area marked,
// areas inside areas indented under them, and during a search only the areas with results, under
// an "Areas with results" heading, each with its count at the right.
//
// Each node's content is a small object holding the row's fields; the row template reads them
// through a converter, so screen readers get a real tree.

#include "pch.h"
#include "SettingsView.h"
#include "SettingsParts.h"
#include "SettingsViewText.h"

namespace settingskit::ui
{
    namespace
    {
        constexpr wchar_t TreePane[] = L"settings:tree";

        struct AreaRow : winrt::implements<AreaRow, foundation::IStringable>
        {
            std::wstring id;
            std::wstring glyph;
            std::wstring title;
            std::wstring count;  // empty when not searching
            size_t results = 0;

            winrt::hstring ToString()
            {
                if (count.empty())
                {
                    return winrt::hstring(title);
                }

                return winrt::hstring(text::Format(L"AreaWithResults", { title, text::FormatCount(L"OneResult", L"ManyResults", results) }));
            }
        };

        _Ret_maybenull_ AreaRow* RowOf(_In_ foundation::IInspectable const& content)
        {
            auto s = content ? content.try_as<foundation::IStringable>() : nullptr;
            return s ? winrt::get_self<AreaRow>(s) : nullptr;
        }

        struct AreaField : winrt::implements<AreaField, xaml::Data::IValueConverter>
        {
            foundation::IInspectable Convert(_In_ foundation::IInspectable const& value, _In_ winrt::Windows::UI::Xaml::Interop::TypeName const&, _In_ foundation::IInspectable const& parameter, _In_ winrt::hstring const&)
            {
                auto row = RowOf(value);
                std::wstring what(winrt::unbox_value_or<winrt::hstring>(parameter, L""));

                if (!row)
                {
                    return winrt::box_value(L"");
                }

                if (what == L"glyph") return winrt::box_value(row->glyph);
                if (what == L"title") return winrt::box_value(row->title);
                if (what == L"count") return winrt::box_value(row->count);
                if (what == L"spoken") return winrt::box_value(std::wstring(row->ToString()));
                if (what == L"hasCount") return winrt::box_value(row->count.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                return winrt::box_value(L"");
            }

            foundation::IInspectable ConvertBack(foundation::IInspectable const&, winrt::Windows::UI::Xaml::Interop::TypeName const&, foundation::IInspectable const&, winrt::hstring const&)
            {
                throw winrt::hresult_not_implemented();
            }
        };

        constexpr wchar_t RowTemplateXaml[] = LR"xaml(
<DataTemplate
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
    <Grid ColumnSpacing="7" MinHeight="26"
          AutomationProperties.Name="{Binding Content, Converter={StaticResource SettingsViewAreaField}, ConverterParameter=spoken}">
        <Grid.ColumnDefinitions>
            <ColumnDefinition Width="16" />
            <ColumnDefinition Width="*" />
            <ColumnDefinition Width="Auto" />
        </Grid.ColumnDefinitions>
        <FontIcon FontFamily="Segoe Fluent Icons, Segoe MDL2 Assets" FontSize="13" VerticalAlignment="Center"
                  Foreground="{ThemeResource TextFillColorSecondaryBrush}"
                  Glyph="{Binding Content, Converter={StaticResource SettingsViewAreaField}, ConverterParameter=glyph}" />
        <TextBlock Grid.Column="1" VerticalAlignment="Center" TextTrimming="CharacterEllipsis"
                   FontFamily="{ThemeResource AppPaneTextFontFamily}" FontSize="{ThemeResource AppPaneTextFontSize}"
                   Text="{Binding Content, Converter={StaticResource SettingsViewAreaField}, ConverterParameter=title}" />
        <TextBlock Grid.Column="2" VerticalAlignment="Center" Margin="8,0,4,0"
                   Foreground="{ThemeResource TextFillColorSecondaryBrush}"
                   FontFamily="{ThemeResource AppPaneTextFontFamily}" FontSize="{ThemeResource AppPaneTextFontSize}"
                   Text="{Binding Content, Converter={StaticResource SettingsViewAreaField}, ConverterParameter=count}"
                   Visibility="{Binding Content, Converter={StaticResource SettingsViewAreaField}, ConverterParameter=hasCount}" />
    </Grid>
</DataTemplate>)xaml";

        constexpr wchar_t ItemStyleXaml[] = LR"xaml(
<Style TargetType="TreeViewItem"
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
    <Setter Property="HorizontalContentAlignment" Value="Stretch" />
    <Setter Property="MinHeight" Value="28" />
</Style>)xaml";

        xaml::DataTemplate RowTemplate()
        {
            static xaml::DataTemplate made{ nullptr };

            if (!made)
            {
                auto resources = xaml::Application::Current().Resources();
                auto key = winrt::box_value(L"SettingsViewAreaField");

                if (!resources.HasKey(key))
                {
                    resources.Insert(key, winrt::make<AreaField>());
                }

                made = xaml::Markup::XamlReader::Load(RowTemplateXaml).as<xaml::DataTemplate>();
            }

            return made;
        }

        // The tree makes and reuses its item containers, and a TreeViewItem's automation peer
        // takes its AutomationId only from the container, so each container gets its area's id
        // here whenever the tree prepares it for a row, and loses it when the row has none.
        struct AreaItemStyle : controls::StyleSelectorT<AreaItemStyle>
        {
            explicit AreaItemStyle(_In_ xaml::Style const& style) :
                m_style(style)
            {
            }

            xaml::Style SelectStyleCore(_In_ foundation::IInspectable const& item, _In_ xaml::DependencyObject const& container)
            {
                auto node = item ? item.try_as<controls::TreeViewNode>() : nullptr;
                auto row = RowOf(node ? node.Content() : item);

                if (container)
                {
                    if (row)
                    {
                        parts::SetAutomationId(container, parts::AutomationId(L"SettingsAreaTreeItem", { row->id }));
                    }
                    else
                    {
                        container.ClearValue(automation::AutomationProperties::AutomationIdProperty());
                    }
                }

                return m_style;
            }

        private:
            xaml::Style m_style{ nullptr };
        };
    }

    xaml::UIElement SettingsWindow::MakeTree()
    {
        m_treeRoot = controls::Grid();
        parts::SetAutomationId(m_treeRoot, L"SettingsTreePane");
        m_treeRoot.Padding(xaml::ThicknessHelper::FromLengths(6, 8, 6, 6));
        m_treeRoot.RowSpacing(2);
        controls::RowDefinition gripRow;
        gripRow.Height(xaml::GridLengthHelper::Auto());
        m_treeRoot.RowDefinitions().Append(gripRow);
        controls::RowDefinition headRow;
        headRow.Height(xaml::GridLengthHelper::Auto());
        m_treeRoot.RowDefinitions().Append(headRow);
        m_treeRoot.RowDefinitions().Append(controls::RowDefinition());

        controls::Grid heading;
        heading.ColumnDefinitions().Append(controls::ColumnDefinition());
        controls::ColumnDefinition buttonColumn;
        buttonColumn.Width(xaml::GridLengthHelper::Auto());
        heading.ColumnDefinitions().Append(buttonColumn);
        controls::Grid grip;
        grip.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });
        grip.IsTabStop(true);
        grip.UseSystemFocusVisuals(true);
        grip.MinHeight(32);
        parts::SetAutomationId(grip, L"SettingsMoveTogetherGrip");
        automation::AutomationProperties::SetName(grip, text::Get(L"MoveSettingsTogether"));
        controls::ToolTipService::SetToolTip(grip, winrt::box_value(text::Get(L"MoveSettingsTogetherTip")));
        controls::ColumnDefinition glyphColumn;
        glyphColumn.Width(xaml::GridLengthHelper::FromPixels(20));
        grip.ColumnDefinitions().Append(glyphColumn);
        grip.ColumnDefinitions().Append(controls::ColumnDefinition());
        controls::FontIcon glyph;
        glyph.Glyph(L"\uE784");
        glyph.FontSize(12);
        glyph.IsHitTestVisible(false);
        grip.Children().Append(glyph);
        controls::TextBlock title;
        title.Text(Title());
        title.Style(StyleFor(StylePart::Text));
        title.VerticalAlignment(xaml::VerticalAlignment::Center);
        title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        title.IsHitTestVisible(false);
        controls::Grid::SetColumn(title, 1);
        grip.Children().Append(title);
        auto const alive = std::weak_ptr<bool>{ m_titleAlive };
        auto const dock = m_host.dock;
        grip.PointerPressed([alive, dock](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args) noexcept
        {
            try
            {
                auto token = alive.lock();
                if (!token || !*token || !args.GetCurrentPoint(sender.as<xaml::UIElement>()).Properties().IsLeftButtonPressed()) { return; }
                dock->OnTabPointerPressed(TreePane, sender.as<xaml::UIElement>(), args);
                args.Handled(true);
            }
            CATCH_LOG();
        });
        grip.PointerMoved([alive, dock](auto const&, input::PointerRoutedEventArgs const& args) noexcept
        {
            try
            {
                auto token = alive.lock();
                if (token && *token) { dock->OnTabPointerMoved(args); }
            }
            CATCH_LOG();
        });
        auto const release = [alive, dock](auto const&, input::PointerRoutedEventArgs const& args) noexcept
        {
            try
            {
                auto token = alive.lock();
                if (token && *token) { dock->OnTabPointerReleased(args); }
            }
            CATCH_LOG();
        };
        grip.PointerReleased(release);
        grip.PointerCaptureLost(release);
        heading.Children().Append(grip);
        controls::Button floatButton;
        floatButton.Style(StyleFor(StylePart::BarButton));
        controls::FontIcon floatIcon;
        floatIcon.Glyph(L"\uE8A7");
        floatButton.Content(floatIcon);
        parts::SetAutomationId(floatButton, L"SettingsFloatTogether");
        automation::AutomationProperties::SetName(floatButton, text::Get(L"FloatSettingsTogether"));
        controls::ToolTipService::SetToolTip(floatButton, winrt::box_value(text::Get(L"FloatSettingsTogether")));
        floatButton.Click([alive, dock](auto const&, auto const&) noexcept
        {
            try
            {
                auto token = alive.lock();
                if (token && *token) { dock->FloatPane(TreePane); }
            }
            CATCH_LOG();
        });
        controls::Grid::SetColumn(floatButton, 1);
        heading.Children().Append(floatButton);
        m_treeRoot.Children().Append(heading);

        m_treeHeading = controls::TextBlock();
        parts::SetAutomationId(m_treeHeading, L"SettingsAreaTreeHeading");
        m_treeHeading.Style(StyleFor(StylePart::Subtle));
        m_treeHeading.Text(text::Get(L"AreasWithResults"));
        m_treeHeading.Margin(xaml::ThicknessHelper::FromLengths(10, 2, 0, 6));
        m_treeHeading.Visibility(xaml::Visibility::Collapsed);
        controls::Grid::SetRow(m_treeHeading, 1);
        m_treeRoot.Children().Append(m_treeHeading);

        m_tree = controls::TreeView();
        parts::SetAutomationId(m_tree, L"SettingsAreaTree");
        m_tree.SelectionMode(controls::TreeViewSelectionMode::Single);
        m_tree.ItemTemplate(RowTemplate());
        m_tree.ItemContainerStyleSelector(winrt::make<AreaItemStyle>(xaml::Markup::XamlReader::Load(ItemStyleXaml).as<xaml::Style>()));
        automation::AutomationProperties::SetName(m_tree, text::Get(L"TreeName"));
        m_tree.ItemInvoked([this](auto&&, controls::TreeViewItemInvokedEventArgs const& args) { OnTreePicked(args.InvokedItem()); });
        controls::Grid::SetRow(m_tree, 2);
        m_treeRoot.Children().Append(m_tree);

        automation::AutomationProperties::SetName(m_treeRoot, Title());
        FillTree();
        return m_treeRoot;
    }

    void SettingsWindow::FillTree()
    {
        if (!m_tree)
        {
            return;
        }

        auto& catalog = *m_host.catalog;
        bool searching = m_search && !std::wstring(m_search.Text()).empty();
        std::map<std::wstring, size_t> counts;

        for (auto const& result : m_found)
        {
            if (auto tab = catalog.FindTab(result.setting->tab))
            {
                counts[tab->area]++;

                if (auto area = catalog.FindArea(tab->area); area && !area->parent.empty())
                {
                    counts[area->parent]++;
                }
            }
        }

        m_treeHeading.Visibility(searching ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        m_treeHeading.Text(text::Get(m_found.empty() ? L"NoAreasHaveResults" : L"AreasWithResults"));

        auto make = [&](Area const& area)
        {
            auto row = winrt::make_self<AreaRow>();
            row->id = area.id;
            row->glyph = area.glyph;
            row->title = area.title;
            row->results = counts.contains(area.id) ? counts[area.id] : 0;
            row->count = searching ? std::to_wstring(row->results) : std::wstring{};
            controls::TreeViewNode node;
            node.Content(row.as<foundation::IInspectable>());
            return node;
        };

        m_selecting = true;
        m_tree.RootNodes().Clear();
        controls::TreeViewNode selected{ nullptr };

        for (auto parent : catalog.Children(L""))
        {
            // The area showing now stays in the tree during a search, so the tree and the tabs agree.
            auto children = catalog.Children(parent->id);
            bool current = parent->id == m_area || std::any_of(children.begin(), children.end(), [this](auto a) { return a->id == m_area; });

            if (searching && !counts.contains(parent->id) && !current)
            {
                continue;
            }

            auto node = make(*parent);

            for (auto child : catalog.Children(parent->id))
            {
                if (searching && !counts.contains(child->id) && child->id != m_area)
                {
                    continue;
                }

                auto childNode = make(*child);
                node.Children().Append(childNode);

                if (child->id == m_area)
                {
                    selected = childNode;
                    node.IsExpanded(true);
                }
            }

            if (searching || parent->id == m_area)
            {
                node.IsExpanded(true);
            }

            if (parent->id == m_area)
            {
                selected = node;
            }

            m_tree.RootNodes().Append(node);
        }

        if (selected)
        {
            try
            {
                m_tree.SelectedNode(selected);
            }
            catch (winrt::hresult_error const&)
            {
                // Fails while the tree isn't on screen yet; it's marked the next time it fills.
                LOG_CAUGHT_EXCEPTION();
            }
        }

        m_selecting = false;
    }

    _Use_decl_annotations_
    void SettingsWindow::OnTreePicked(foundation::IInspectable const& item)
    {
        auto node = item.try_as<controls::TreeViewNode>();
        auto row = node ? RowOf(node.Content()) : nullptr;

        if (!row)
        {
            return;
        }

        m_selecting = true;
        ShowArea(row->id);
        m_selecting = false;

        // Opening and closing tabs moves focus to them; picking in the tree keeps it here.
        m_host.dock->FocusPane(TreePane);
    }
}
