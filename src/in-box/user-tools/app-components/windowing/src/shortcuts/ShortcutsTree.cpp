// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The shortcuts view's left half: search, the chips (All, Changed, Conflicts, Unassigned, then the
// app's pages), and a real tree of groups and commands, so screen readers read each group and row.
// Each row's text lives in its node as a small object of fields, and the row template reads the
// fields through a small converter, so no control is shared between rows when the tree reuses them.

#include "pch.h"
#include "ShortcutsView.h"
#include "ShortcutsParts.h"
#include "ShortcutsText.h"

namespace commandkit::ui
{
    using namespace parts;

    namespace
    {
        enum Field : size_t
        {
            KindField,  // "g" for a group, "c" for a command
            NameField,
            LineField,
            KeysField,  // the keys as the row shows them, or empty
            MarkField,  // MarkConflict, MarkWindowsKey, MarkChanged, or empty
            SpokenField,
            CountField,
            IdField,
            FieldCount,
        };

        // What a row's mark is. Codes, not text: the row template has the words.
        constexpr wchar_t MarkConflict[] = L"conflict";
        constexpr wchar_t MarkWindowsKey[] = L"windowsKey";
        constexpr wchar_t MarkChanged[] = L"changed";

        wchar_t const* MarkCode(_In_ ShortcutMark mark)
        {
            switch (mark)
            {
            case ShortcutMark::Conflict: return MarkConflict;
            case ShortcutMark::WindowsKey: return MarkWindowsKey;
            case ShortcutMark::Changed: return MarkChanged;
            default: return L"";
            }
        }

        // A command's reasons as one line for screen readers, each said once.
        std::wstring JoinedReasons(_In_ std::vector<commandkit::Conflict> const& conflicts, _In_ bool app)
        {
            std::wstring words;

            for (auto const& c : conflicts)
            {
                if ((c.kind == commandkit::Conflict::Kind::App) == app && !c.reason.empty() && words.find(c.reason) == std::wstring::npos)
                {
                    words += (words.empty() ? L"" : L" ") + c.reason;
                }
            }

            return words;
        }

        // The converter's name in the app's resources, where the row template finds it.
        constexpr wchar_t ConverterKey[] = L"ShortcutsTreeField";

        // A row's text, kept in its node. Its text for screen readers is also what the row says
        // when anything asks the node's content for its text.
        struct RowData : winrt::implements<RowData, foundation::IStringable>
        {
            std::vector<std::wstring> fields;

            winrt::hstring ToString()
            {
                return winrt::hstring(fields[SpokenField]);
            }
        };

        foundation::IInspectable MakeRowData(_In_ std::vector<std::wstring> fields)
        {
            auto row = winrt::make_self<RowData>();
            fields.resize(FieldCount);
            row->fields = std::move(fields);
            return row.as<foundation::IInspectable>();
        }

        // Every node in this tree holds a RowData.
        std::vector<std::wstring> FieldsOf(_In_ foundation::IInspectable const& content)
        {
            auto row = content ? content.try_as<foundation::IStringable>() : nullptr;
            return row ? winrt::get_self<RowData>(row)->fields : std::vector<std::wstring>(FieldCount);
        }

        // Turns a node's fields into what each part of a row shows.
        struct FieldConverter : winrt::implements<FieldConverter, xaml::Data::IValueConverter>
        {
            foundation::IInspectable Convert(_In_ foundation::IInspectable const& value, _In_ winrt::Windows::UI::Xaml::Interop::TypeName const&, _In_ foundation::IInspectable const& parameter, _In_ winrt::hstring const&)
            {
                auto fields = FieldsOf(value);
                std::wstring what(winrt::unbox_value_or<winrt::hstring>(parameter, L""));
                bool group = fields[KindField] == L"g";
                bool command = fields[KindField] == L"c";
                bool keys = command && !fields[KeysField].empty();
                auto visible = [](bool on) { return winrt::box_value(on ? xaml::Visibility::Visible : xaml::Visibility::Collapsed); };

                if (what == L"name") return winrt::box_value(fields[NameField]);
                if (what == L"line") return winrt::box_value(fields[LineField]);
                if (what == L"keys") return winrt::box_value(fields[KeysField]);
                if (what == L"count") return winrt::box_value(fields[CountField]);
                if (what == L"spoken") return winrt::box_value(fields[SpokenField]);
                if (what == L"isGroup") return visible(group);
                if (what == L"isCommand") return visible(command);
                if (what == L"hasKeys") return visible(keys);
                if (what == L"noKeys") return visible(command && !keys);
                if (what == L"isConflict") return visible(command && fields[MarkField] == MarkConflict);
                if (what == L"isWindowsKey") return visible(command && fields[MarkField] == MarkWindowsKey);
                if (what == L"isChanged") return visible(command && fields[MarkField] == MarkChanged);
                if (what == L"weight") return winrt::box_value(group ? winrt::Microsoft::UI::Text::FontWeights::SemiBold() : winrt::Microsoft::UI::Text::FontWeights::Normal());
                return winrt::box_value(L"");
            }

            foundation::IInspectable ConvertBack(_In_ foundation::IInspectable const&, _In_ winrt::Windows::UI::Xaml::Interop::TypeName const&, _In_ foundation::IInspectable const&, _In_ winrt::hstring const&)
            {
                throw winrt::hresult_not_implemented();
            }
        };

        // The rows' columns: the name takes the rest, then the command line, the shortcut, and
        // the mark (Conflict, Windows key, or Changed), narrower when the tree is narrow. The
        // template is made for each set of widths: @LINE@, @KEYS@, and @MARK@ are replaced, and so
        // are @NONE@, @CONFLICT@, @WINDOWSKEY@, and @CHANGED@ with the words.
        struct Columns
        {
            double line;
            double keys;
            double mark;
        };

        constexpr Columns ColumnTiers[] = { { 80, 96, 68 }, { 120, 130, 76 }, { 150, 170, 84 } };
        constexpr double ColumnSpacing = 8;

        size_t TierFor(_In_ double treeWidth)
        {
            return treeWidth >= 760 ? 2 : treeWidth >= 560 ? 1 : 0;
        }

        // The row's right margin matches the headings' right padding (MakeLeft), so the last
        // column lines up with its heading and the tree's scroll bar doesn't cover it.
        constexpr wchar_t RowTemplateXaml[] = LR"xaml(
<DataTemplate
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
    <Grid ColumnSpacing="8" Margin="0,0,20,0" MinHeight="{ThemeResource AppRowHeight}"
          AutomationProperties.Name="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=spoken}">
        <Grid.ColumnDefinitions>
            <ColumnDefinition Width="*" />
            <ColumnDefinition Width="@LINE@" />
            <ColumnDefinition Width="@KEYS@" />
            <ColumnDefinition Width="@MARK@" />
        </Grid.ColumnDefinitions>
        <TextBlock FontSize="13" VerticalAlignment="Center" TextTrimming="CharacterEllipsis"
                   Foreground="{ThemeResource TextFillColorPrimaryBrush}"
                   Text="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=name}"
                   FontWeight="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=weight}" />
        <TextBlock Grid.Column="1" Grid.ColumnSpan="3" FontSize="13" VerticalAlignment="Center" HorizontalAlignment="Right"
                   TextTrimming="CharacterEllipsis" Foreground="{ThemeResource TextFillColorSecondaryBrush}"
                   Text="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=count}"
                   Visibility="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=isGroup}" />
        <TextBlock Grid.Column="1" FontFamily="{ThemeResource AppCodeFontFamily}" FontSize="11" VerticalAlignment="Center"
                   TextTrimming="CharacterEllipsis" Foreground="{ThemeResource TextFillColorSecondaryBrush}"
                   Text="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=line}"
                   Visibility="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=isCommand}" />
        <Border Grid.Column="2" HorizontalAlignment="Left" VerticalAlignment="Center"
                Background="{ThemeResource ControlFillColorSecondaryBrush}" BorderBrush="{ThemeResource ControlStrokeColorDefaultBrush}"
                BorderThickness="1" CornerRadius="3" Padding="5,0,5,1"
                Visibility="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=hasKeys}">
            <TextBlock FontFamily="{ThemeResource AppCodeFontFamily}" FontSize="11" TextTrimming="CharacterEllipsis" Foreground="{ThemeResource TextFillColorPrimaryBrush}"
                       Text="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=keys}" />
        </Border>
        <TextBlock Grid.Column="2" Text="@NONE@" FontSize="13" VerticalAlignment="Center"
                   Foreground="{ThemeResource TextFillColorSecondaryBrush}"
                   Visibility="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=noKeys}" />
        <StackPanel Grid.Column="3" Orientation="Horizontal" Spacing="4" HorizontalAlignment="Right" VerticalAlignment="Center"
                    Visibility="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=isConflict}">
            <FontIcon FontFamily="Segoe Fluent Icons, Segoe MDL2 Assets" FontSize="11" Glyph="&#xE7BA;"
                      Foreground="{ThemeResource SystemFillColorCriticalBrush}" />
            <TextBlock Text="@CONFLICT@" FontSize="11" VerticalAlignment="Center" Foreground="{ThemeResource SystemFillColorCriticalBrush}" />
        </StackPanel>
        <TextBlock Grid.Column="3" Text="@WINDOWSKEY@" FontSize="11" HorizontalAlignment="Right" VerticalAlignment="Center"
                   TextTrimming="CharacterEllipsis" Foreground="{ThemeResource TextFillColorSecondaryBrush}"
                   Visibility="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=isWindowsKey}" />
        <TextBlock Grid.Column="3" Text="@CHANGED@" FontSize="11" HorizontalAlignment="Right" VerticalAlignment="Center"
                   Foreground="{ThemeResource AccentTextFillColorPrimaryBrush}"
                   Visibility="{Binding Content, Converter={StaticResource ShortcutsTreeField}, ConverterParameter=isChanged}" />
    </Grid>
</DataTemplate>)xaml";

        constexpr wchar_t ItemStyleXaml[] = LR"xaml(
<Style TargetType="TreeViewItem"
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
    <Setter Property="HorizontalContentAlignment" Value="Stretch" />
    <Setter Property="MinHeight" Value="28" />
</Style>)xaml";

        // The tree makes and reuses its item containers, and a TreeViewItem's automation peer
        // takes its AutomationId only from the container, so each container gets its command's id
        // here whenever the tree prepares it for a row. Groups have only their shown path, which
        // isn't a stable id, so a group's container has none.
        struct CommandItemStyle : controls::StyleSelectorT<CommandItemStyle>
        {
            explicit CommandItemStyle(_In_ xaml::Style const& style) :
                m_style(style)
            {
            }

            xaml::Style SelectStyleCore(_In_ foundation::IInspectable const& item, _In_ xaml::DependencyObject const& container)
            {
                auto node = item ? item.try_as<controls::TreeViewNode>() : nullptr;
                auto fields = FieldsOf(node ? node.Content() : item);

                if (container)
                {
                    if (fields[KindField] == L"c" && !fields[IdField].empty())
                    {
                        SetAutomationId(container, AutomationId(L"ShortcutsCommandTreeItem", { fields[IdField] }));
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

        std::wstring CountWords(_In_ size_t n)
        {
            return text::FormatCount(L"CommandCountOne", L"CommandCountMany", n);
        }

        // The keys as the row shows them ("Ctrl+K, Ctrl+M or F2"), or empty.
        std::wstring JoinedKeys(_In_ std::vector<commandkit::Shortcut> const& keys)
        {
            std::wstring out;

            for (auto const& k : keys)
            {
                out = out.empty() ? commandkit::DisplayText(k) : text::Format(L"KeysOr", { out, commandkit::DisplayText(k) });
            }

            return out;
        }

        // The same, or None: what the row shows, so search finds what's on screen.
        std::wstring KeysText(_In_ std::vector<commandkit::Shortcut> const& keys)
        {
            auto out = JoinedKeys(keys);
            return out.empty() ? text::Get(L"RowNone") : out;
        }
    }

    _Use_decl_annotations_
    xaml::DataTemplate ShortcutsView::RowTemplate(size_t tier)
    {
        if (m_rowTemplates.size() < std::size(ColumnTiers))
        {
            m_rowTemplates.resize(std::size(ColumnTiers), nullptr);
        }

        auto& slot = m_rowTemplates[tier];

        if (!slot)
        {
            // The template finds the converter by name in the app's resources.
            auto resources = xaml::Application::Current().Resources();
            auto key = winrt::box_value(ConverterKey);

            if (!resources.HasKey(key))
            {
                resources.Insert(key, winrt::make<FieldConverter>());
            }

            auto const& columns = ColumnTiers[tier];
            std::wstring xamlText = RowTemplateXaml;
            auto replace = [&xamlText](std::wstring_view token, std::wstring const& value)
            {
                xamlText.replace(xamlText.find(token), token.size(), value);
            };

            replace(L"@LINE@", std::to_wstring(m_host.showLineNames ? static_cast<int>(columns.line) : 0));
            replace(L"@KEYS@", std::to_wstring(static_cast<int>(columns.keys)));
            replace(L"@MARK@", std::to_wstring(static_cast<int>(columns.mark)));
            replace(L"@NONE@", XmlEscaped(text::Get(L"RowNone")));
            replace(L"@CONFLICT@", XmlEscaped(text::Get(L"RowConflict")));
            replace(L"@WINDOWSKEY@", XmlEscaped(text::Get(L"RowWindowsKey")));
            replace(L"@CHANGED@", XmlEscaped(text::Get(L"RowChanged")));
            slot = xaml::Markup::XamlReader::Load(xamlText).as<xaml::DataTemplate>();
        }

        return slot;
    }

    xaml::FrameworkElement ShortcutsView::MakeLeft()
    {
        controls::Grid left;
        for (int i = 0; i < 3; i++)
        {
            controls::RowDefinition row;
            row.Height(xaml::GridLengthHelper::Auto());
            left.RowDefinitions().Append(row);
        }

        left.RowDefinitions().Append(controls::RowDefinition());

        controls::Grid bar;
        bar.Style(PartStyle(L"ShortcutsBar"));
        bar.BorderThickness(xaml::ThicknessHelper::FromUniformLength(0));
        controls::TextBox search;
        SetAutomationId(search, L"ShortcutsSearchBox");
        search.PlaceholderText(text::Get(L"SearchPlaceholder"));
        search.Text(m_search);
        automation::AutomationProperties::SetName(search, text::Get(L"SearchName"));
        automation::AutomationProperties::SetHelpText(search, text::Get(m_host.showLineNames ? L"SearchHelp" : L"SearchHelpNoLines"));
        search.TextChanged([this, search](auto&&, auto&&)
            {
                m_search = Lower(std::wstring(search.Text()));
                QueueRebuild();
            });
        bar.Children().Append(search);

        // The chips on their own line under the search, wrapping when narrow.
        controls::Grid chips;
        chips.Style(PartStyle(L"ShortcutsBar"));
        chips.Padding(xaml::ThicknessHelper::FromLengths(8, 0, 8, 6));
        controls::Grid::SetRow(chips, 1);
        m_chipWrap = std::make_unique<WrapRow>(6, 6);
        chips.Children().Append(m_chipWrap->Root());
        m_chips.clear();
        m_badges.clear();
        struct ChipInfo
        {
            wchar_t const* label;
            size_t show;
            wchar_t const* key;  // the chip's AutomationId suffix
        };

        ChipInfo const infos[] = {
            { L"ChipAll", ShowAll, L"all" },
            { L"ChipChanged", ShowChanged, L"changed" },
            { L"ChipConflicts", ShowConflicts, L"conflicts" },
            { L"ChipUnassigned", ShowUnassigned, L"unassigned" },
        };

        for (auto const& [label, show, key] : infos)
        {
            auto chip = Chip(text::Get(label));
            SetAutomationId(chip, AutomationId(L"ShortcutsFilterChip", { key }));
            auto which = show;

            if (show == ShowConflicts)
            {
                m_conflictCount = Text(L"", L"ShortcutsErrorText");
                SetAutomationId(m_conflictCount, L"ShortcutsConflictCount");
                m_conflictCount.FontSize(12);
                m_conflictCount.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                chip.Content().as<controls::StackPanel>().Children().Append(m_conflictCount);
            }

            chip.Click([this, which](auto&&, auto&&)
                {
                    m_show = which;
                    UpdateChips();
                    ApplyShow();
                    QueueRebuild();
                });
            m_chipWrap->Add(chip);
            m_chips.push_back(chip);
        }

        // The app's pages, each with a chip after those.
        for (size_t i = 0; i < m_pages.size(); i++)
        {
            auto const& page = m_pages[i];
            auto chip = Chip(page.label, page.glyph.empty() ? nullptr : page.glyph.c_str());

            // No style of its own: it takes the chip's foreground, like the chip's label, so it
            // reads on a picked chip too.
            controls::TextBlock badge;
            badge.VerticalAlignment(xaml::VerticalAlignment::Center);
            badge.FontSize(12);
            badge.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            chip.Content().as<controls::StackPanel>().Children().Append(badge);
            m_badges.push_back(badge);

            if (!page.toolTip.empty())
            {
                controls::ToolTipService::SetToolTip(chip, winrt::box_value(page.toolTip));
            }

            chip.Click([this, i](auto&&, auto&&) { ShowPage(i); });
            m_chipWrap->Add(chip);
            m_chips.push_back(chip);
        }

        left.Children().Append(bar);
        left.Children().Append(chips);

        // Column headings, lined up with the template's columns (SetColumns sets their widths).
        m_heads = controls::Grid();
        m_heads.ColumnSpacing(ColumnSpacing);
        m_heads.Padding(xaml::ThicknessHelper::FromLengths(36, 6, 20, 4));
        std::pair<wchar_t const*, int32_t> heads[] = { { L"HeadCommand", 0 }, { L"HeadCommandLine", 1 }, { L"HeadShortcut", 2 } };

        for (auto const& [label, column] : heads)
        {
            if (column == 1 && !m_host.showLineNames)
            {
                continue;
            }

            auto head = Text(text::Get(label), L"ShortcutsFaintText");
            head.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            controls::Grid::SetColumn(head, column);
            m_heads.Children().Append(head);
        }

        automation::AutomationProperties::SetAccessibilityView(m_heads, peers::AccessibilityView::Raw);
        controls::Grid::SetRow(m_heads, 2);
        left.Children().Append(m_heads);

        m_tree = controls::TreeView();
        SetAutomationId(m_tree, L"ShortcutsCommandTree");
        m_tree.SelectionMode(controls::TreeViewSelectionMode::Single);
        m_tree.ItemContainerStyleSelector(winrt::make<CommandItemStyle>(xaml::Markup::XamlReader::Load(ItemStyleXaml).as<xaml::Style>()));
        m_tree.CanReorderItems(false);
        automation::AutomationProperties::SetName(m_tree, text::Get(L"TreeName"));
        controls::Grid::SetRow(m_tree, 3);
        m_tree.ItemInvoked([this](auto&&, controls::TreeViewItemInvokedEventArgs const& args) { OnNodePicked(args.InvokedItem()); });
        m_tree.SelectionChanged([this](auto&&, controls::TreeViewSelectionChangedEventArgs const& args)
            {
                if (args.AddedItems().Size() > 0)
                {
                    OnNodePicked(args.AddedItems().GetAt(0));
                }
            });
        left.Children().Append(m_tree);

        // The pages, made after their chips so a page can set its chip's badge as it's made.
        m_pageContent.clear();

        for (auto const& page : m_pages)
        {
            auto content = page.makeContent ? page.makeContent() : nullptr;

            if (content)
            {
                controls::Grid::SetRow(content, 2);
                controls::Grid::SetRowSpan(content, 2);
                content.Visibility(xaml::Visibility::Collapsed);
                left.Children().Append(content);
            }

            m_pageContent.push_back(content);
        }

        UpdateChips();
        return left;
    }

    void ShortcutsView::UpdateChips()
    {
        for (size_t i = 0; i < m_chips.size(); i++)
        {
            m_chips[i].IsChecked(m_show == i);
        }
    }

    void ShortcutsView::ApplyShow()
    {
        bool page = ShownPage() != nullptr;

        if (m_tree)
        {
            m_tree.Visibility(page ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }

        if (m_heads)
        {
            m_heads.Visibility(page ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }

        for (size_t i = 0; i < m_pageContent.size(); i++)
        {
            if (m_pageContent[i])
            {
                m_pageContent[i].Visibility(m_show == ShowFirstPage + i ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            }
        }
    }

    _Use_decl_annotations_
    void ShortcutsView::SetColumns(double treeWidth)
    {
        if (m_chipWrap)
        {
            m_chipWrap->Arrange(treeWidth - 16);
        }

        auto tier = TierFor(treeWidth);

        if (!m_tree || !m_heads || static_cast<int>(tier) == m_tier)
        {
            return;
        }

        bool first = m_tier < 0;
        m_tier = static_cast<int>(tier);
        auto const& columns = ColumnTiers[tier];
        m_heads.ColumnDefinitions().Clear();

        for (double width : { -1.0, m_host.showLineNames ? columns.line : 0.0, columns.keys, columns.mark })
        {
            controls::ColumnDefinition column;
            column.Width(width < 0 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::FromPixels(width));
            m_heads.ColumnDefinitions().Append(column);
        }

        m_tree.ItemTemplate(RowTemplate(tier));

        // The rows already shown keep their old template until they're made again.
        if (!first)
        {
            Rebuild();
        }
    }

    _Use_decl_annotations_
    void ShortcutsView::OnNodePicked(foundation::IInspectable const& item)
    {
        auto node = item.try_as<controls::TreeViewNode>();

        if (!node)
        {
            return;
        }

        auto fields = FieldsOf(node.Content());

        if (fields[KindField] == L"c" && fields[IdField] != m_selected)
        {
            if (m_capturing)
            {
                EndCapture(false);
            }

            m_selected = fields[IdField];
            ShowDetail();
        }
    }

    _Use_decl_annotations_
    std::wstring ShortcutsView::CommandIdOf(xaml::UIElement const& container) const
    {
        auto node = m_tree && container ? m_tree.NodeFromContainer(container) : nullptr;
        auto fields = FieldsOf(node ? node.Content() : nullptr);
        return fields[KindField] == L"c" ? fields[IdField] : std::wstring{};
    }

    _Use_decl_annotations_
    bool ShortcutsView::Matches(commandkit::CommandInfo const& info) const
    {
        auto registry = m_host.registry;
        auto keys = registry->Effective(info.id);

        switch (m_show)
        {
        case ShowChanged:
            if (!registry->IsOverridden(info.id)) return false;
            break;
        case ShowConflicts:
            if (!m_conflicted.contains(info.id)) return false;
            break;
        case ShowUnassigned:
            if (!keys.empty()) return false;
            break;
        default:
            // All, and the app's pages.
            break;
        }

        if (m_search.empty())
        {
            return true;
        }

        return ContainsText(info.name, m_search) || (m_host.showLineNames && ContainsText(info.lineName, m_search)) || ContainsText(info.description, m_search) ||
            ContainsText(info.id, m_search) || ContainsText(info.group, m_search) || ContainsText(KeysText(keys), m_search);
    }

    void ShortcutsView::QueueRebuild()
    {
        if (m_queued)
        {
            return;
        }

        m_queued = true;
        RunLater(m_alive, [this]
            {
                m_queued = false;
                Rebuild();
                ShowDetail();
            });
    }

    void ShortcutsView::Rebuild()
    {
        auto registry = m_host.registry;

        if (!m_tree || !registry)
        {
            return;
        }

        m_conflicted.clear();
        std::map<std::wstring, std::vector<commandkit::Conflict>> conflictsOf;

        for (auto& c : registry->FindConflicts())
        {
            if (c.kind == commandkit::Conflict::Kind::App)
            {
                m_conflicted.insert(c.commandId);
            }

            conflictsOf[c.commandId].push_back(std::move(c));
        }

        if (m_conflictCount)
        {
            m_conflictCount.Text(m_conflicted.empty() ? L"" : std::to_wstring(m_conflicted.size()));
        }

        if (m_chipWrap)
        {
            m_chipWrap->Rearrange();
        }

        // How many shown commands each group holds, its subgroups' included.
        std::vector<commandkit::CommandInfo const*> shown;
        std::map<std::wstring, size_t> counts;

        for (auto info : registry->Commands())
        {
            // A command only scripts and other programs use has no keys to set.
            if (info->hidden || !Matches(*info))
            {
                continue;
            }

            shown.push_back(info);
            std::wstring path = info->group;

            while (!path.empty())
            {
                counts[path]++;
                auto cut = path.rfind(L" > ");
                path = cut == std::wstring::npos ? std::wstring{} : path.substr(0, cut);
            }
        }

        // Clear the selection while its node is still in the tree. WinUI's TreeView frees the
        // handlers of a selected node that was taken out of the tree twice when the selection later
        // changes, which corrupts the heap. Clearing can fail while the tree is being torn down;
        // that's logged and the rebuild goes on.
        try
        {
            m_tree.SelectedNodes().Clear();
        }
        catch (winrt::hresult_error const&)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        auto roots = m_tree.RootNodes();
        roots.Clear();
        std::map<std::wstring, controls::TreeViewNode> groups;
        controls::TreeViewNode selected{ nullptr };

        for (auto const& path : registry->Groups())
        {
            auto count = counts.find(path);

            if (count == counts.end())
            {
                continue;
            }

            auto cut = path.rfind(L" > ");
            std::wstring name = cut == std::wstring::npos ? path : path.substr(cut + 3);
            std::wstring parent = cut == std::wstring::npos ? std::wstring{} : path.substr(0, cut);
            std::vector<std::wstring> fields(FieldCount);
            fields[KindField] = L"g";
            fields[NameField] = name;
            fields[CountField] = CountWords(count->second);
            fields[SpokenField] = text::Format(L"SpokenGroup", { name, fields[CountField] });
            fields[IdField] = path;
            controls::TreeViewNode node;
            node.Content(MakeRowData(std::move(fields)));
            node.IsExpanded(true);
            auto up = groups.find(parent);
            (up != groups.end() ? up->second.Children() : roots).Append(node);
            groups.insert_or_assign(path, node);
        }

        for (auto info : shown)
        {
            static std::vector<commandkit::Conflict> const noConflicts;
            auto keys = registry->Effective(info->id);
            auto found = conflictsOf.find(info->id);
            auto const& conflicts = found != conflictsOf.end() ? found->second : noConflicts;
            auto markKind = MarkFor(conflicts, registry->IsOverridden(info->id));
            std::wstring mark = MarkCode(markKind);
            auto keysText = JoinedKeys(keys);
            std::vector<std::wstring> fields(FieldCount);
            fields[KindField] = L"c";
            fields[NameField] = info->name;
            fields[LineField] = m_host.showLineNames ? info->lineName : std::wstring{};
            fields[KeysField] = keysText;
            fields[MarkField] = mark;
            auto keysSpoken = keys.empty() ? text::Get(L"SpokenNoShortcut") : text::Format(L"SpokenShortcut", { keysText });
            std::wstring spoken = m_host.showLineNames ? text::Format(L"SpokenCommandWithLine", { info->name, info->lineName, keysSpoken }) : text::Format(L"SpokenCommand", { info->name, keysSpoken });

            if (markKind == ShortcutMark::Conflict)
            {
                auto words = JoinedReasons(conflicts, true);
                spoken = text::Format(L"SpokenConflict", { spoken, !words.empty() ? words : text::Get(L"SpokenConflictUnknown") });
            }

            if (markKind == ShortcutMark::Conflict || markKind == ShortcutMark::WindowsKey)
            {
                auto words = JoinedReasons(conflicts, false);

                if (!words.empty())
                {
                    spoken = text::Format(L"SpokenWindowsKey", { spoken, words });
                }
            }
            else if (markKind == ShortcutMark::Changed)
            {
                spoken = text::Format(L"SpokenChanged", { spoken });
            }

            fields[SpokenField] = spoken;
            fields[IdField] = info->id;
            controls::TreeViewNode node;
            node.Content(MakeRowData(std::move(fields)));
            auto group = groups.find(info->group);
            (group != groups.end() ? group->second.Children() : roots).Append(node);

            if (info->id == m_selected)
            {
                selected = node;
            }
        }

        if (selected)
        {
            // Fails when the node isn't on screen yet; the details still show the picked command.
            try
            {
                m_tree.SelectedNode(selected);
            }
            catch (winrt::hresult_error const&)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }
}
