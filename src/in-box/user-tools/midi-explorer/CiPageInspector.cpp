// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiPage.h"
#include "CiPageParts.h"
#include "MidiCiPropertyBody.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midiexplorer::resources;

namespace midiexplorer
{
    namespace
    {
        enum class InspectorTab : int32_t
        {
            Fields = 0,
            Json = 1,
            SysEx = 2,
            Ump = 3,
        };

        xaml::Media::Brush Brush(wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        controls::InfoBar MakeInfoBar(winrt::hstring const& message, controls::InfoBarSeverity severity)
        {
            controls::InfoBar bar{};
            bar.Message(message);
            bar.Severity(severity);
            bar.IsOpen(true);
            bar.IsClosable(false);
            return bar;
        }

        // JSON in color: keys, strings, numbers and true/false/null each get their own brush
        void AppendJsonRuns(controls::TextBlock const& block, std::wstring_view text)
        {
            namespace docs = winrt::Microsoft::UI::Xaml::Documents;
            std::wstring plain{};

            auto flush = [&]()
            {
                if (!plain.empty())
                {
                    docs::Run run{};
                    run.Text(winrt::hstring{ plain });
                    block.Inlines().Append(run);
                    plain.clear();
                }
            };

            auto add = [&](std::wstring_view token, wchar_t const* brushKey)
            {
                flush();
                docs::Run run{};
                run.Text(winrt::hstring{ token });
                run.Foreground(Brush(brushKey));
                block.Inlines().Append(run);
            };

            size_t i{ 0 };

            while (i < text.size())
            {
                auto const c = text[i];

                if (c == L'"')
                {
                    size_t end = i + 1;
                    bool escaped{ false };

                    for (; end < text.size(); end++)
                    {
                        if (escaped) escaped = false;
                        else if (text[end] == L'\\') escaped = true;
                        else if (text[end] == L'"') break;
                    }

                    end = (std::min)(end + 1, text.size());

                    // a string followed by a colon is a key
                    size_t next = end;
                    while (next < text.size() && (text[next] == L' ' || text[next] == L'\t')) next++;

                    add(text.substr(i, end - i), next < text.size() && text[next] == L':' ? L"CiJsonKeyBrush" : L"CiJsonStringBrush");
                    i = end;
                }
                else if (c == L'-' || (c >= L'0' && c <= L'9'))
                {
                    size_t end = i + 1;
                    while (end < text.size() && (std::iswdigit(text[end]) || text[end] == L'.' || text[end] == L'e' || text[end] == L'E' || text[end] == L'+' || text[end] == L'-')) end++;
                    add(text.substr(i, end - i), L"CiJsonNumberBrush");
                    i = end;
                }
                else if (text.substr(i).starts_with(L"true") || text.substr(i).starts_with(L"null"))
                {
                    add(text.substr(i, 4), L"CiJsonLiteralBrush");
                    i += 4;
                }
                else if (text.substr(i).starts_with(L"false"))
                {
                    add(text.substr(i, 5), L"CiJsonLiteralBrush");
                    i += 5;
                }
                else
                {
                    plain.push_back(c);
                    i++;
                }
            }

            flush();
        }

        controls::Border MakeCodeBlock(winrt::hstring const& text, bool json = false)
        {
            controls::Border border{};
            border.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));
            border.Padding(xaml::ThicknessHelper::FromLengths(10, 8, 10, 8));
            border.Background(Brush(L"SubtleFillColorSecondaryBrush"));
            border.BorderBrush(Brush(L"ControlStrokeColorDefaultBrush"));
            border.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));

            if (!json)
            {
                auto block = MakeMono(text, 12);
                block.TextWrapping(xaml::TextWrapping::Wrap);
                border.Child(block);
                return border;
            }

            // JSON in color, in slices of a few hundred lines: one text block holding every token of
            // a long reply is slow to lay out, and several smaller ones aren't
            constexpr size_t LinesPerSlice{ 300 };
            controls::StackPanel slices{};
            std::wstring_view const all{ text };
            size_t start{ 0 };

            while (start < all.size())
            {
                size_t end{ start };

                for (size_t lines = 0; end < all.size() && lines < LinesPerSlice; lines++)
                {
                    auto const next = all.find(L'\n', end);
                    end = next == std::wstring_view::npos ? all.size() : next + 1;
                }

                // a slice's last line break is the gap between slices
                auto slice = all.substr(start, end - start);

                if (!slice.empty() && slice.back() == L'\n')
                {
                    slice.remove_suffix(1);
                }

                auto block = MakeMono(L"", 12);
                block.TextWrapping(xaml::TextWrapping::NoWrap);
                AppendJsonRuns(block, slice);
                slices.Children().Append(block);
                start = end;
            }

            // JSON keeps its indenting: long lines scroll sideways instead of wrapping to the edge
            controls::ScrollViewer scroller{};
            scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
            scroller.HorizontalScrollMode(controls::ScrollMode::Auto);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            scroller.VerticalScrollMode(controls::ScrollMode::Disabled);
            scroller.Content(slices);
            border.Child(scroller);
            return border;
        }

        // a heading with buttons on the right
        controls::Grid MakeBlockTitle(winrt::hstring const& title, std::initializer_list<controls::Button> buttons)
        {
            controls::Grid grid{};
            grid.ColumnDefinitions().Append(controls::ColumnDefinition{});
            controls::ColumnDefinition right{};
            right.Width(xaml::GridLengthHelper::Auto());
            grid.ColumnDefinitions().Append(right);

            auto label = MakeLabel(title, 13);
            label.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            grid.Children().Append(label);

            controls::StackPanel panel{};
            panel.Orientation(controls::Orientation::Horizontal);
            panel.Spacing(6);

            for (auto const& button : buttons)
            {
                panel.Children().Append(button);
            }

            controls::Grid::SetColumn(panel, 1);
            grid.Children().Append(panel);
            return grid;
        }

        void AddCell(controls::Grid const& grid, xaml::FrameworkElement const& element, int32_t row, int32_t column, int32_t columnSpan = 1)
        {
            controls::Grid::SetRow(element, row);
            controls::Grid::SetColumn(element, column);

            if (columnSpan > 1)
            {
                controls::Grid::SetColumnSpan(element, columnSpan);
            }

            grid.Children().Append(element);
        }

        int32_t AddRow(controls::Grid const& grid)
        {
            controls::RowDefinition definition{};
            definition.Height(xaml::GridLengthHelper::Auto());
            grid.RowDefinitions().Append(definition);
            return static_cast<int32_t>(grid.RowDefinitions().Size()) - 1;
        }

        std::wstring JsonValueText(json::IJsonValue const& value)
        {
            if (value == nullptr)
            {
                return {};
            }

            switch (value.ValueType())
            {
            case json::JsonValueType::String:
                return std::wstring{ value.GetString() };
            case json::JsonValueType::Number:
            {
                auto const number = value.GetNumber();
                return number == static_cast<double>(static_cast<int64_t>(number)) ? std::to_wstring(static_cast<int64_t>(number)) : std::to_wstring(number);
            }
            case json::JsonValueType::Boolean:
                return std::wstring{ res::GetString(value.GetBoolean() ? L"CiYes" : L"CiNo") };
            case json::JsonValueType::Array:
            {
                std::wstring text{};

                for (auto const& item : value.GetArray())
                {
                    if (!text.empty()) text += L", ";
                    text += JsonValueText(item);
                }

                return text;
            }
            case json::JsonValueType::Object:
                return std::wstring{ value.Stringify() };
            default:
                return {};
            }
        }
    }

    // ------------------------------------------------------------------------------ list content

    _Use_decl_annotations_
    xaml::UIElement CiPage::MakeConversationRowContent(ci::ConversationRow const& row)
    {
        controls::Grid grid{};
        grid.ColumnSpacing(8);

        // the same widths as the header row in MainWindow.xaml, so the columns line up
        for (auto const width : ConversationColumnWidths)
        {
            controls::ColumnDefinition column{};
            column.Width(width < 0 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::FromPixels(width));
            grid.ColumnDefinitions().Append(column);
        }

        auto const first = m_conversation->FirstMessage(row);
        bool const sent = row.Direction == ci::MessageDirection::Sent;

        auto number = MakeLabel(winrt::hstring{ std::to_wstring(row.Number) }, 12, L"TextFillColorTertiaryBrush");
        number.HorizontalTextAlignment(xaml::TextAlignment::Right);
        AddCell(grid, number, 0, 0);

        AddCell(grid, MakeMono(winrt::hstring{ TimeText(row) }, 11, L"TextFillColorSecondaryBrush"), 0, 1);

        controls::FontIcon direction{};
        direction.FontSize(12);
        direction.Glyph(sent ? L"\uE74A" : L"\uE74B");
        direction.Foreground(Brush(sent ? L"AccentTextFillColorPrimaryBrush"
            : (row.Kind == ci::RowKind::Unasked || row.Kind == ci::RowKind::Report) ? L"SystemFillColorCautionBrush" : L"SystemFillColorSuccessBrush"));
        xaml::Automation::AutomationProperties::SetName(direction, res::GetString(sent ? L"CiDirectionSent" : L"CiDirectionReceived"));
        AddCell(grid, direction, 0, 2);

        auto title = MakeLabel(winrt::hstring{ RowTitle(row) }, 13);
        title.TextWrapping(xaml::TextWrapping::NoWrap);
        title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);

        bool const broadcast = first != nullptr && first->Decoded.DestinationMuid == ci::BroadcastMuid;

        // a short, dim note after the name: who it went to, or which request it is
        std::wstring note{};

        if (broadcast)
        {
            note = res::GetString(L"CiRowBroadcast");
        }
        else if (first != nullptr && first->Decoded.Definition != nullptr && first->Decoded.Definition->Category == ci::MessageCategory::PropertyExchange)
        {
            if (auto const requestId = first->Decoded.Number(L"requestId"); requestId.has_value())
            {
                note = res::FormatString(L"CiRowRequestIdFormat", static_cast<int32_t>(*requestId));
            }
        }

        if (!note.empty())
        {
            winrt::Microsoft::UI::Xaml::Documents::Run dim{};
            dim.Text(winrt::hstring{ L"   " + note });
            dim.FontSize(11);
            dim.Foreground(Brush(L"TextFillColorTertiaryBrush"));
            title.Inlines().Append(dim);
        }

        if (row.Kind == ci::RowKind::Reply)
        {
            title.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 0, 0));
        }

        AddCell(grid, title, 0, 3);

        uint32_t const other = first == nullptr ? 0 : (sent ? first->Decoded.DestinationMuid : first->Decoded.SourceMuid);
        auto who = MakeLabel(winrt::hstring{ DeviceName(other) }, 12, L"TextFillColorSecondaryBrush");
        who.TextWrapping(xaml::TextWrapping::NoWrap);
        who.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        AddCell(grid, who, 0, 4);

        // what happened, in a word
        winrt::hstring result{};
        wchar_t const* brush{ nullptr };

        switch (row.Kind)
        {
        case ci::RowKind::Request:
            if (row.State == ci::RowState::Waiting) { result = res::GetString(L"CiResultWaiting"); brush = L"SystemFillColorCautionBrush"; }
            else if (row.State == ci::RowState::NoReply) { result = res::GetString(L"CiResultNoReply"); brush = L"SystemFillColorCriticalBrush"; }
            else if (row.Replies.size() > 1) { result = res::FormatString(L"CiResultRepliesFormat", static_cast<int32_t>(row.Replies.size())); }
            else if (broadcast) { result = res::GetString(L"CiResultOneReply"); }
            else { result = res::GetString(L"CiResultAnswered"); brush = L"SystemFillColorSuccessBrush"; }
            break;

        case ci::RowKind::Reply:
        {
            auto const header = m_conversation->Header(row);
            auto const id = first != nullptr && first->Decoded.Definition != nullptr ? first->Decoded.Definition->Id : std::wstring{};

            if (row.State == ci::RowState::Waiting)
            {
                result = res::FormatString(L"CiResultChunksFormat", static_cast<int32_t>(row.Messages.size()), static_cast<int32_t>(row.ChunkCount));
                brush = L"SystemFillColorCautionBrush";
            }
            else if (row.State == ci::RowState::Incomplete)
            {
                result = res::GetString(L"CiResultIncomplete");
                brush = L"SystemFillColorCriticalBrush";
            }
            else if (id == L"Nak")
            {
                result = res::GetString(L"CiResultNak");
                brush = L"SystemFillColorCriticalBrush";
            }
            else if (header != nullptr && header.HasKey(L"status"))
            {
                auto const status = static_cast<int32_t>(JsonNumber(header, L"status", 0));
                result = winrt::hstring{ std::to_wstring(status) };
                brush = status >= 200 && status < 300 ? L"SystemFillColorSuccessBrush" : L"SystemFillColorCriticalBrush";
            }
            else
            {
                result = res::GetString(L"CiResultOk");
                brush = L"SystemFillColorSuccessBrush";
            }
            break;
        }

        case ci::RowKind::Report:
            result = res::GetString(L"CiResultReport");
            brush = L"AccentTextFillColorPrimaryBrush";
            break;

        default:
            result = res::GetString(sent ? L"CiResultSent" : L"CiResultUnasked");
            break;
        }

        auto chip = MakeChip(result, brush);
        chip.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        AddCell(grid, chip, 0, 5);

        xaml::Automation::AutomationProperties::SetName(grid, winrt::hstring{ std::format(L"{} {}, {}, {}", row.Number, RowTitle(row), DeviceName(other), std::wstring{ result }) });
        return grid;
    }

    _Use_decl_annotations_
    xaml::UIElement CiPage::MakeDeviceContent(uint32_t muid)
    {
        // a small tile, then the name and details
        controls::Grid row{};
        row.ColumnSpacing(10);
        controls::ColumnDefinition tileColumn{};
        tileColumn.Width(xaml::GridLengthHelper::Auto());
        row.ColumnDefinitions().Append(tileColumn);
        row.ColumnDefinitions().Append(controls::ColumnDefinition{});

        bool const isThisApp = IsThisApp(muid);

        controls::Border tile{};
        tile.Width(30);
        tile.Height(22);
        tile.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(4));
        tile.VerticalAlignment(xaml::VerticalAlignment::Top);
        tile.Margin(xaml::ThicknessHelper::FromLengths(0, 2, 0, 0));
        tile.Background(Brush(L"SubtleFillColorSecondaryBrush"));
        controls::FontIcon icon{};
        icon.Glyph(isThisApp ? L"\uE7F4" : L"\uEC4F");
        icon.FontSize(13);
        icon.Foreground(Brush(isThisApp ? L"TextFillColorSecondaryBrush" : L"AccentTextFillColorPrimaryBrush"));
        tile.Child(icon);
        row.Children().Append(tile);

        controls::StackPanel panel{};
        panel.Spacing(2);
        controls::Grid::SetColumn(panel, 1);
        row.Children().Append(panel);

        auto const device = FindDevice(muid);

        auto name = MakeLabel(winrt::hstring{ DeviceName(muid) }, 13);
        name.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        panel.Children().Append(name);

        if (isThisApp)
        {
            panel.Children().Append(MakeLabel(res::FormatString(L"CiThisAppDetailsFormat", ci::MuidText(muid)), 11, L"TextFillColorSecondaryBrush"));
            return row;
        }

        if (device == nullptr)
        {
            return row;
        }

        auto const maker = m_sysExIds.NameFor(device->Manufacturer);
        auto const version = device->Version == 1 ? L"1.1" : device->Version == 2 ? L"1.2" : L"?";

        panel.Children().Append(MakeLabel(res::FormatString(L"CiDeviceDetailsFormat", ci::MuidText(muid), std::wstring{ version },
            maker.empty() ? ci::HexBytes(device->Manufacturer) : maker), 11, L"TextFillColorSecondaryBrush"));

        // small chips on one line, as in the design; the left column is wide enough for all three
        controls::StackPanel chips{};
        chips.Orientation(controls::Orientation::Horizontal);
        chips.Spacing(3);
        chips.Margin(xaml::ThicknessHelper::FromLengths(0, 4, 0, 0));

        struct Category { uint8_t Bit; wchar_t const* Key; };

        for (auto const& category : { Category{ 0x08, L"CiCategoryPropertyExchange" }, Category{ 0x04, L"CiCategoryProfiles" }, Category{ 0x10, L"CiCategoryProcessInquiry" } })
        {
            bool const offered = (device->Categories & category.Bit) != 0;
            // capability tags are small square-cornered labels, as in the design
            auto chip = MakeChip(res::GetString(category.Key), offered ? L"TextFillColorSecondaryBrush" : L"TextFillColorDisabledBrush", true);

            if (!offered)
            {
                xaml::Automation::AutomationProperties::SetName(chip, res::FormatString(L"CiCategoryNotOfferedFormat", res::GetString(category.Key)));

                if (auto const label = ChipLabel(chip))
                {
                    label.TextDecorations(winrt::Windows::UI::Text::TextDecorations::Strikethrough);
                }
            }

            chips.Children().Append(chip);
        }

        panel.Children().Append(chips);
        return row;
    }

    _Use_decl_annotations_
    controls::ListViewItem CiPage::MakeRequestItem(ci::MessageDefinition const& message, bool offered, ci::ProfileRequest const* request, std::wstring_view key)
    {
        controls::Grid grid{};
        grid.ColumnSpacing(10);
        controls::ColumnDefinition iconColumn{};
        iconColumn.Width(xaml::GridLengthHelper::Auto());
        grid.ColumnDefinitions().Append(iconColumn);
        grid.ColumnDefinitions().Append(controls::ColumnDefinition{});
        controls::ColumnDefinition right{};
        right.Width(xaml::GridLengthHelper::Auto());
        grid.ColumnDefinitions().Append(right);

        controls::FontIcon icon{};
        icon.FontSize(13);
        icon.Foreground(Brush(offered ? L"TextFillColorSecondaryBrush" : L"TextFillColorDisabledBrush"));
        // the catalog names an icon; a message without one gets its category's. A profile's request
        // can name its own.
        auto const& iconText = request != nullptr && !request->Icon.empty() ? request->Icon : message.Icon;
        wchar_t glyph{ message.Category == ci::MessageCategory::PropertyExchange ? L'\uE8A5'
            : message.Category == ci::MessageCategory::Profiles ? L'\uE8F1'
            : message.Category == ci::MessageCategory::ProcessInquiry ? L'\uE9D9'
            : L'\uE946' };

        if (uint32_t code{ 0 }; !iconText.empty() && ::swscanf_s(iconText.c_str(), L"%x", &code) == 1 && code >= 0xE000 && code <= 0xF8FF)
        {
            glyph = static_cast<wchar_t>(code);
        }

        icon.Glyph(winrt::hstring{ &glyph, 1 });
        grid.Children().Append(icon);

        auto title = request != nullptr ? m_catalog.Title(request->Title, request->TitleResource) : std::wstring{};

        if (title.empty())
        {
            title = m_catalog.Title(message.Title, message.TitleResource);
        }

        auto titleBlock = MakeLabel(winrt::hstring{ title }, 13, offered ? nullptr : L"TextFillColorTertiaryBrush");
        controls::Grid::SetColumn(titleBlock, 1);
        grid.Children().Append(titleBlock);

        auto id = MakeMono(winrt::hstring{ std::format(L"{:02X}", message.SubId2) }, 11, L"TextFillColorTertiaryBrush");
        id.IsTextSelectionEnabled(false);
        controls::Grid::SetColumn(id, 2);
        grid.Children().Append(id);

        controls::ListViewItem item{};
        item.Tag(winrt::box_value(winrt::hstring{ request != nullptr ? key : std::wstring_view{ message.Id } }));
        item.Content(grid);
        item.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
        item.Padding(xaml::ThicknessHelper::FromLengths(20, 0, 8, 0));
        item.MinHeight(30);
        xaml::Automation::AutomationProperties::SetName(item, winrt::hstring{ title });

        auto description = request != nullptr ? m_catalog.Title(request->Description, request->DescriptionResource) : std::wstring{};

        if (description.empty())
        {
            description = m_catalog.Title(message.Description, message.DescriptionResource);
        }

        if (!description.empty())
        {
            controls::ToolTipService::SetToolTip(item, winrt::box_value(winrt::hstring{ description }));
        }

        return item;
    }

    // ------------------------------------------------------------------------------- the inspector

    _Use_decl_annotations_
    void CiPage::ShowRow(uint32_t rowNumber) noexcept
    {
        try
        {
            m_form.reset();
            m_controls.FormHost.Visibility(xaml::Visibility::Collapsed);
            m_controls.FormHost.Content(nullptr);
            m_controls.InspectorTabs.Visibility(xaml::Visibility::Visible);
            m_controls.InspectorContent.Visibility(xaml::Visibility::Visible);

            if (rowNumber != m_selectedRow)
            {
                m_highlightField.clear();
            }

            m_selectedRow = rowNumber;
            m_controls.InspectorChips.Children().Clear();

            auto const row = m_conversation->Row(rowNumber);
            auto const first = row == nullptr ? nullptr : m_conversation->FirstMessage(*row);

            if (row == nullptr || first == nullptr)
            {
                m_selectedRow = 0;
                m_controls.InspectorTitle.Text(res::GetString(L"CiInspectorEmptyTitle"));
                m_controls.InspectorDirection.Visibility(xaml::Visibility::Collapsed);
                m_controls.InspectorSubtitle.Text(res::GetString(L"CiInspectorEmptyText"));
                m_controls.InspectorSubtitle.Visibility(xaml::Visibility::Visible);
                m_controls.InspectorTabs.Visibility(xaml::Visibility::Collapsed);
                m_controls.InspectorContent.Content(nullptr);
                UpdateCount();
                return;
            }

            auto const& decoded = first->Decoded;

            m_controls.InspectorTitle.Text(winrt::hstring{ RowTitle(*row) });

            bool const sent = row->Direction == ci::MessageDirection::Sent;
            m_controls.InspectorDirection.Glyph(sent ? L"\uE74A" : L"\uE74B");
            m_controls.InspectorDirection.Foreground(Brush(sent ? L"AccentTextFillColorPrimaryBrush" : L"SystemFillColorSuccessBrush"));
            m_controls.InspectorDirection.Visibility(xaml::Visibility::Visible);

            // the header's pills read a little stronger than the ones in lists
            auto strong = [](controls::Grid const& chip)
            {
                if (auto const label = ChipLabel(chip))
                {
                    label.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                    label.Foreground(Brush(L"TextFillColorPrimaryBrush"));
                }

                return chip;
            };

            auto chips = m_controls.InspectorChips.Children();
            chips.Append(strong(MakeChip(winrt::hstring{ std::format(L"0x{:02X}", decoded.SubId2) })));
            chips.Append(strong(decoded.Version == 1 || decoded.Version == 2
                ? MakeChip(res::FormatString(L"CiFormatChipNamedFormat", static_cast<int32_t>(decoded.Version), std::wstring{ decoded.Version == 1 ? L"1.1" : L"1.2" }))
                : MakeChip(res::FormatString(L"CiFormatChipFormat", static_cast<int32_t>(decoded.Version)))));

            // a Property Exchange reply's status, where it can be seen at once
            if (auto const header = m_conversation->Header(*row); header != nullptr && row->Kind == ci::RowKind::Reply && header.HasKey(L"status"))
            {
                auto const status = static_cast<int32_t>(JsonNumber(header, L"status", 0));
                auto const meaning = TryGetString(L"CiPeStatus_" + std::to_wstring(status));
                chips.Append(MakeChip(winrt::hstring{ meaning.empty() ? std::to_wstring(status) : std::to_wstring(status) + L" " + meaning },
                    status >= 200 && status < 300 ? L"SystemFillColorSuccessBrush" : L"SystemFillColorCriticalBrush"));
            }

            if (row->Guessed)
            {
                chips.Append(MakeChip(res::GetString(L"CiChipGuessed"), L"SystemFillColorCautionBrush"));
            }

            // a plain account of where the message went and what it answers
            size_t bytes{ 0 };
            size_t packets{ 0 };

            for (auto const number : row->Messages)
            {
                if (auto const message = m_conversation->Message(number))
                {
                    bytes += message->Decoded.Payload.size() + 2;
                    packets += message->Packets.size();
                }
            }

            // "this app" in the middle of a sentence, "This app" in a list
            auto inSentence = [&](uint32_t muid)
            {
                return IsThisApp(muid) ? std::wstring{ res::GetString(L"CiThisAppInSentence") } : DeviceName(muid);
            };

            std::wstring subtitle{ res::FormatString(L"CiSubtitleFromToFormat", inSentence(decoded.SourceMuid), inSentence(decoded.DestinationMuid),
                static_cast<int32_t>(row->Group) + 1, GroupedNumber(bytes), GroupedNumber(packets)) };

            if (row->Answers != 0)
            {
                subtitle += res::FormatString(L"CiSubtitleAnswersFormat", static_cast<int32_t>(row->Answers));
            }

            if (row->Messages.size() > 1)
            {
                subtitle += res::FormatString(L"CiSubtitleChunksFormat", static_cast<int32_t>(row->Messages.size()));
            }

            m_controls.InspectorSubtitle.Text(winrt::hstring{ subtitle });
            m_controls.InspectorSubtitle.Visibility(xaml::Visibility::Visible);


            ShowTab();
            UpdateCount();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the message.")
    }

    void CiPage::ShowTab() noexcept
    {
        try
        {
            auto const row = m_conversation->Row(m_selectedRow);

            if (row == nullptr || m_form)
            {
                return;
            }

            // the checked tab, or the first
            uint32_t index{ 0 };
            uint32_t position{ 0 };

            for (auto const& child : m_controls.InspectorTabs.Children())
            {
                if (auto const tab = child.try_as<controls::RadioButton>(); tab != nullptr && winrt::unbox_value_or<bool>(tab.IsChecked(), false))
                {
                    index = position;
                }

                ++position;
            }

            xaml::UIElement view{ nullptr };

            switch (static_cast<InspectorTab>(index))
            {
            case InspectorTab::Json: view = JsonView(*row); break;
            case InspectorTab::SysEx: view = SysExView(*row); break;
            case InspectorTab::Ump: view = UmpView(*row); break;
            default: view = FieldsView(*row); break;
            }

            m_controls.InspectorContent.Content(view);
            m_controls.InspectorContent.ChangeView(nullptr, 0.0, nullptr, true);
        }
        catch (...)
        {
            // Say so, rather than leave the last tab's view up, which looks like the tab did nothing.
            // The reason is technical, but it's what a bug report needs.
            std::wstring reason{};

            try
            {
                throw;
            }
            catch (winrt::hresult_error const& ex)
            {
                reason = std::format(L"0x{:08X} {}", static_cast<uint32_t>(ex.code()), std::wstring{ ex.message() });
                MIDIAPP_LOG_HRESULT_EXCEPTION(ex, L"Unable to show the tab.");
            }
            catch (std::exception const& ex)
            {
                reason = std::wstring{ winrt::to_hstring(ex.what()) };
                MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show the tab.");
            }
            catch (...)
            {
                MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show the tab.");
            }

            try
            {
                controls::InfoBar failed{};
                failed.Title(res::GetString(L"CiTabFailed"));
                failed.Message(winrt::hstring{ reason });
                failed.Severity(controls::InfoBarSeverity::Error);
                failed.IsClosable(false);
                failed.IsOpen(true);
                m_controls.InspectorContent.Content(failed);
            }
            catch (...)
            {
            }
        }
    }

    _Use_decl_annotations_
    std::wstring CiPage::FieldTitle(ci::FieldDefinition const& field) const
    {
        auto title = m_catalog.Title(field.Title, field.TitleResource);
        return title.empty() ? field.Id : title;
    }

    _Use_decl_annotations_
    std::wstring CiPage::ValueText(ci::DecodedMessage const& message, ci::DecodedField const& field, std::wstring& meaning) const
    {
        auto const described = ci::DescribeFieldValue(m_catalog, message, field);
        meaning = described.Meaning;

        if (!described.RangeMeaning.empty())
        {
            meaning += meaning.empty() ? described.RangeMeaning : L" \u00B7 " + described.RangeMeaning;
        }

        if (field.Definition == nullptr)
        {
            return described.Value;
        }

        auto const& definition = *field.Definition;
        auto value = described.Value;

        if (definition.Type == ci::FieldType::Muid && field.HasNumber)
        {
            meaning = DeviceName(static_cast<uint32_t>(field.Number));
        }
        else if (definition.Type == ci::FieldType::ManufacturerId)
        {
            meaning = m_sysExIds.NameFor(message.BytesOf(field));
        }
        else if (definition.Type == ci::FieldType::ProfileId)
        {
            auto const bytes = message.BytesOf(field);

            if (bytes.size() == 5)
            {
                auto const kind = bytes[0] == ci::UniversalNonRealTime
                    ? res::FormatString(L"CiProfileStandardFormat", static_cast<int32_t>(bytes[3]), static_cast<int32_t>(bytes[4]))
                    : res::FormatString(L"CiProfileManufacturerFormat", m_sysExIds.NameFor(bytes.first(3)));
                meaning = meaning.empty() ? std::wstring{ kind } : meaning + L" \u00B7 " + std::wstring{ kind };
            }
        }

        if (!definition.Unit.empty() && field.HasNumber)
        {
            // a size reads better grouped, the way the customer's Windows writes numbers: 1,024 bytes
            value = GroupedNumber(field.Number);

            auto const unit = TryGetString(L"CiUnit_" + definition.Unit);
            value += L" " + (unit.empty() ? definition.Unit : unit);
        }

        if (field.Truncated)
        {
            meaning += (meaning.empty() ? L"" : L" \u00B7 ") + std::wstring{ res::GetString(L"CiFieldCutShort") };
        }

        return value;
    }

    _Use_decl_annotations_
    xaml::UIElement CiPage::FieldsView(ci::ConversationRow const& row)
    {
        controls::StackPanel panel{};
        panel.Spacing(10);

        // one broken packet can repeat thousands of times, so only the first few are listed
        constexpr size_t MaximumProblems{ 20 };
        auto const problems = ProblemsFor(row);

        for (size_t i = 0; i < problems.size() && i < MaximumProblems; i++)
        {
            panel.Children().Append(MakeInfoBar(problems[i], controls::InfoBarSeverity::Warning));
        }

        // A reply in chunks repeats the same fields in every chunk. The joined resource comes first,
        // then the first chunk's fields, and the rest are listed in brief, folded away.
        bool const chunked = row.Messages.size() > 1;
        xaml::UIElement resourceFirst{ nullptr };

        if (chunked)
        {
            panel.Children().Append(ChunkList(row));
            resourceFirst = ResourceView(row);

            if (resourceFirst != nullptr)
            {
                panel.Children().Append(resourceFirst);
            }
        }

        bool firstMessage{ true };

        for (auto const number : row.Messages)
        {
            auto const message = m_conversation->Message(number);

            if (message == nullptr)
            {
                continue;
            }

            if (!firstMessage)
            {
                break;
            }

            firstMessage = false;
            auto const& decoded = message->Decoded;

            // read with the API too: what every other app would see
            bool apiAgrees{ false };

            try
            {
                auto const fromApi = midi2ci::MidiCapabilityInquiryMessage::FromSystemExclusiveData(winrt::single_threaded_vector<uint8_t>(std::vector<uint8_t>{ decoded.Payload }));
                bool const apiRead = fromApi != nullptr && fromApi.IsValid();
                bool const catalogRead = decoded.Definition != nullptr && decoded.Problems.empty();

                if (!apiRead && catalogRead)
                {
                    panel.Children().Append(MakeInfoBar(res::GetString(L"CiApiCouldNotRead"), controls::InfoBarSeverity::Error));
                }
                else if (apiRead && decoded.Definition == nullptr)
                {
                    panel.Children().Append(MakeInfoBar(res::GetString(L"CiApiReadCatalogDidNot"), controls::InfoBarSeverity::Informational));
                }
                else if (apiRead && catalogRead)
                {
                    apiAgrees = true;
                }
            }
            catch (...)
            {
            }

            if (chunked)
            {
                auto heading = MakeLabel(res::FormatString(L"CiChunkHeadingFormat",
                    static_cast<int32_t>(decoded.Number(L"chunkNumber").value_or(0)), static_cast<int32_t>(decoded.Number(L"chunkCount").value_or(0))), 13);
                heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                panel.Children().Append(heading);
            }

            controls::Grid grid{};
            grid.ColumnSpacing(10);
            grid.RowSpacing(2);

            for (auto const width : { 190.0, 130.0, -1.0 })
            {
                controls::ColumnDefinition column{};
                column.Width(width < 0 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::FromPixels(width));
                grid.ColumnDefinitions().Append(column);
            }

            auto header = AddRow(grid);
            AddCell(grid, MakeLabel(res::GetString(L"CiColumnField"), 12, L"TextFillColorTertiaryBrush"), header, 0);
            AddCell(grid, MakeLabel(res::GetString(L"CiColumnBytes"), 12, L"TextFillColorTertiaryBrush"), header, 1);
            AddCell(grid, MakeLabel(res::GetString(L"CiColumnValue"), 12, L"TextFillColorTertiaryBrush"), header, 2);

            auto addSection = [&](winrt::hstring const& title)
            {
                auto const r = AddRow(grid);
                auto label = MakeLabel(title, 11, L"TextFillColorTertiaryBrush");
                label.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                label.CharacterSpacing(40);
                label.Margin(xaml::ThicknessHelper::FromLengths(0, 10, 0, 2));
                label.Text(winrt::hstring{ UpperCase(std::wstring{ title }) });
                AddCell(grid, label, r, 0, 3);
            };

            std::function<void(ci::DecodedField const&, int32_t)> addField = [&](ci::DecodedField const& field, int32_t indent)
            {
                if (field.Definition == nullptr)
                {
                    return;
                }

                auto const r = AddRow(grid);
                grid.RowDefinitions().GetAt(static_cast<uint32_t>(r)).MinHeight(26);

                // a thin line under each row, as in the design
                controls::Border divider{};
                divider.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 0, 0, 1));
                divider.BorderBrush(Brush(L"ControlStrokeColorDefaultBrush"));
                divider.IsHitTestVisible(false);
                AddCell(grid, divider, r, 0, 3);

                controls::StackPanel name{};
                name.Orientation(controls::Orientation::Horizontal);
                name.Spacing(7);
                name.Margin(xaml::ThicknessHelper::FromLengths(indent * 16.0, 0, 0, 0));
                name.VerticalAlignment(xaml::VerticalAlignment::Center);

                xaml::Shapes::Rectangle swatch{};
                swatch.Width(8);
                swatch.Height(8);
                swatch.RadiusX(2);
                swatch.RadiusY(2);
                swatch.Fill(Brush(KindBrushKey(field.Definition->Kind)));
                swatch.VerticalAlignment(xaml::VerticalAlignment::Center);
                name.Children().Append(swatch);

                auto const title = indent > 0 && field.Definition->Title.empty() ? std::wstring{ res::GetString(L"CiListItem") } : FieldTitle(*field.Definition);
                name.Children().Append(MakeLabel(winrt::hstring{ title }, 12, field.Present ? L"TextFillColorSecondaryBrush" : L"TextFillColorDisabledBrush"));

                if (auto const description = m_catalog.Title(field.Definition->Description, field.Definition->DescriptionResource); !description.empty())
                {
                    controls::ToolTipService::SetToolTip(name, winrt::box_value(winrt::hstring{ description }));
                }

                AddCell(grid, name, r, 0);

                if (!field.Present)
                {
                    AddCell(grid, MakeMono(L"\u2014", 11, L"TextFillColorDisabledBrush"), r, 1);
                    AddCell(grid, MakeLabel(res::FormatString(L"CiFieldNotSentFormat", static_cast<int32_t>(field.Definition->SinceVersion)), 12, L"TextFillColorDisabledBrush"), r, 2);
                    return;
                }

                auto const bytes = decoded.BytesOf(field);
                auto bytesText = bytes.size() > 6
                    ? std::format(L"{} \u2026 {}", ci::HexBytes(bytes.first(2)), ci::HexBytes(bytes.last(1)))
                    : ci::HexBytes(bytes);

                if (field.Definition->Type == ci::FieldType::List)
                {
                    bytesText = res::FormatString(L"CiBytesCountFormat", static_cast<int32_t>(bytes.size()));
                }

                auto bytesBlock = MakeMono(winrt::hstring{ bytesText }, 11, L"TextFillColorSecondaryBrush");
                bytesBlock.VerticalAlignment(xaml::VerticalAlignment::Center);
                controls::ToolTipService::SetToolTip(bytesBlock, winrt::box_value(res::FormatString(L"CiBytesRangeFormat",
                    static_cast<int32_t>(field.Offset) + 1, static_cast<int32_t>(field.Offset + field.Length))));
                AddCell(grid, bytesBlock, r, 1);

                std::wstring meaning{};
                auto value = ValueText(decoded, field, meaning);

                if (value.size() > 400)
                {
                    value = value.substr(0, 400) + L"\u2026";
                }

                // one line: what the value means, then the value itself, dimmed. The hex is already in
                // the Bytes column, so a hex value isn't repeated after a meaning.
                bool const isJson = field.Definition->Type == ci::FieldType::Json;
                auto valueBlock = isJson ? MakeMono(L"", 11) : MakeLabel(L"", 12);
                valueBlock.IsTextSelectionEnabled(true);

                // a MUID is a number first, with the device it names after it, and so is a value
                // the catalog asks to show that way, such as a note number and its drum
                bool const isMuid = field.Definition->Type == ci::FieldType::Muid;
                bool const numberFirst = isMuid || field.Definition->Display == ci::FieldDisplay::DecimalAndMeaning;

                winrt::Microsoft::UI::Xaml::Documents::Run primary{};
                primary.Text(winrt::hstring{ numberFirst || meaning.empty() ? value : meaning });

                if (isMuid)
                {
                    primary.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                }

                if (field.Definition->Prominent)
                {
                    primary.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                }

                valueBlock.Inlines().Append(primary);

                if (numberFirst && !meaning.empty())
                {
                    winrt::Microsoft::UI::Xaml::Documents::Run secondary{};
                    secondary.Text(winrt::hstring{ L"   " + meaning });
                    secondary.Foreground(Brush(L"TextFillColorSecondaryBrush"));
                    valueBlock.Inlines().Append(secondary);
                }

                valueBlock.VerticalAlignment(xaml::VerticalAlignment::Center);

                // text, JSON and bodies stay on one line; the JSON tab has all of it
                auto const type = field.Definition->Type;

                if (type == ci::FieldType::Text || type == ci::FieldType::Json || type == ci::FieldType::PropertyBody || type == ci::FieldType::Bytes)
                {
                    valueBlock.TextWrapping(xaml::TextWrapping::NoWrap);
                    valueBlock.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    valueBlock.MaxLines(1);
                    controls::ToolTipService::SetToolTip(valueBlock, winrt::box_value(winrt::hstring{ value.size() > 1000 ? value.substr(0, 1000) + L"\u2026" : value }));
                }

                AddCell(grid, valueBlock, r, 2);

                // clicking a field lights up its bytes on the SysEx tab
                auto const id = field.Id();
                name.Tapped([this, id](auto&&, auto&&)
                {
                    m_highlightField = id;

                    if (m_controls.InspectorTabs.Children().Size() > static_cast<uint32_t>(InspectorTab::SysEx))
                    {
                        if (auto const tab = m_controls.InspectorTabs.Children().GetAt(static_cast<uint32_t>(InspectorTab::SysEx)).try_as<controls::RadioButton>())
                        {
                            tab.IsChecked(true);
                        }
                    }
                });

                // a list the catalog says is a curve is drawn as a graph too, above its rows
                if (auto const plot = MakeFieldPlot(field, winrt::hstring{ title }); plot != nullptr)
                {
                    plot.Margin(xaml::ThicknessHelper::FromLengths((indent + 1) * 16.0, 8, 0, 10));
                    AddCell(grid, plot, AddRow(grid), 0, 3);
                }

                // a list can run to a thousand items, a velocity curve for one, and each is a row of controls
                constexpr size_t MaximumListRows{ 200 };
                size_t listed{ 0 };

                for (auto const& item : field.Items)
                {
                    if (listed++ == MaximumListRows)
                    {
                        auto const more = AddRow(grid);
                        auto note = MakeLabel(res::FormatString(L"CiListMoreNotShownFormat", GroupedNumber(field.Items.size() - MaximumListRows)), 12, L"TextFillColorTertiaryBrush");
                        note.Margin(xaml::ThicknessHelper::FromLengths((indent + 1) * 16.0, 4, 0, 4));
                        AddCell(grid, note, more, 0, 3);
                        break;
                    }

                    addField(item, indent + 1);
                }
            };

            addSection(res::GetString(L"CiSectionEveryMessage"));

            for (auto const& field : decoded.Header)
            {
                addField(field, 0);
            }

            if (decoded.Definition != nullptr)
            {
                addSection(winrt::hstring{ m_catalog.Title(decoded.Definition->Title, decoded.Definition->TitleResource) });

                for (auto const& field : decoded.Fields)
                {
                    addField(field, 0);
                }
            }

            if (decoded.UndescribedLength > 0)
            {
                auto const r = AddRow(grid);
                AddCell(grid, MakeLabel(res::GetString(decoded.Definition == nullptr ? L"CiFieldTheRest" : L"CiFieldExtraBytes"), 12, L"TextFillColorSecondaryBrush"), r, 0);
                AddCell(grid, MakeMono(res::FormatString(L"CiBytesCountFormat", static_cast<int32_t>(decoded.UndescribedLength)), 11, L"TextFillColorSecondaryBrush"), r, 1);

                auto const rest = std::span<uint8_t const>{ decoded.Payload }.subspan(decoded.UndescribedOffset, decoded.UndescribedLength);
                std::wstring text{};

                for (auto const b : rest)
                {
                    text.push_back(b >= 0x20 && b < 0x7F ? static_cast<wchar_t>(b) : L'.');
                }

                controls::StackPanel restPanel{};
                restPanel.Children().Append(MakeMono(winrt::hstring{ ci::HexBytes(rest.first(std::min<size_t>(rest.size(), 64))) }, 11));
                restPanel.Children().Append(MakeLabel(res::FormatString(L"CiFieldAsTextFormat", text.substr(0, 64)), 11, L"TextFillColorSecondaryBrush"));
                AddCell(grid, restPanel, r, 2);
            }

            panel.Children().Append(grid);

            if (apiAgrees)
            {
                panel.Children().Append(MakeInfoBar(res::GetString(L"CiApiAgrees"), controls::InfoBarSeverity::Informational));
            }
        }

        if (!chunked)
        {
            if (auto resource = ResourceView(row); resource != nullptr)
            {
                panel.Children().Append(resource);
            }
        }

        return panel;
    }

    _Use_decl_annotations_
    xaml::UIElement CiPage::ChunkList(ci::ConversationRow const& row)
    {
        // the other chunks, in brief: what changes from one to the next
        controls::Grid brief{};
        brief.ColumnSpacing(16);
        brief.RowSpacing(2);

        for (int i = 0; i < 3; i++)
        {
            controls::ColumnDefinition column{};
            column.Width(xaml::GridLengthHelper::Auto());
            brief.ColumnDefinitions().Append(column);
        }

        auto const headings = AddRow(brief);
        AddCell(brief, MakeLabel(res::GetString(L"CiField_ChunkNumber"), 11, L"TextFillColorTertiaryBrush"), headings, 0);
        AddCell(brief, MakeLabel(res::GetString(L"CiColumnBytes"), 11, L"TextFillColorTertiaryBrush"), headings, 1);
        AddCell(brief, MakeLabel(res::GetString(L"CiField_BodyLength"), 11, L"TextFillColorTertiaryBrush"), headings, 2);

        uint32_t listed{ 0 };

        for (size_t i = 1; i < row.Messages.size() && listed < 500; i++, listed++)
        {
            auto const message = m_conversation->Message(row.Messages[i]);

            if (message == nullptr)
            {
                continue;
            }

            auto const r = AddRow(brief);
            AddCell(brief, MakeMono(winrt::hstring{ std::to_wstring(message->Decoded.Number(L"chunkNumber").value_or(0)) }, 11), r, 0);
            AddCell(brief, MakeMono(winrt::hstring{ GroupedNumber(message->Decoded.Payload.size() + 2) }, 11, L"TextFillColorSecondaryBrush"), r, 1);
            AddCell(brief, MakeMono(winrt::hstring{ GroupedNumber(message->Decoded.Number(L"bodyLength").value_or(0)) }, 11, L"TextFillColorSecondaryBrush"), r, 2);
        }

        controls::Expander more{};
        more.Header(winrt::box_value(res::FormatString(L"CiMoreChunksFormat", static_cast<int32_t>(row.Messages.size() - 1))));
        more.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        more.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
        more.Content(brief);
        return more;
    }

    _Use_decl_annotations_
    xaml::UIElement CiPage::ResourceView(ci::ConversationRow const& row)
    {
        auto const first = m_conversation->FirstMessage(row);

        if (first == nullptr || first->Decoded.Definition == nullptr || first->Decoded.Definition->Category != ci::MessageCategory::PropertyExchange || row.State != ci::RowState::Done)
        {
            return nullptr;
        }

        auto const header = m_conversation->Header(row);
        json::JsonObject askedHeader{ nullptr };

        if (row.Answers != 0)
        {
            if (auto const request = m_conversation->Row(row.Answers))
            {
                askedHeader = m_conversation->Header(*request);
            }
        }

        controls::StackPanel panel{};
        panel.Spacing(6);

        // the header's own fields, with the status in words
        if (header != nullptr && header.Size() > 0)
        {
            auto title = MakeLabel(winrt::hstring{ UpperCase(std::wstring{ res::GetString(L"CiSectionHeader") }) }, 11, L"TextFillColorTertiaryBrush");
            title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            title.CharacterSpacing(40);
            panel.Children().Append(title);

            // the same Field and Value rows as the message's own fields
            controls::Grid rows{};
            rows.ColumnSpacing(10);
            controls::ColumnDefinition keyColumn{};
            keyColumn.Width(xaml::GridLengthHelper::FromPixels(190));
            rows.ColumnDefinitions().Append(keyColumn);
            rows.ColumnDefinitions().Append(controls::ColumnDefinition{});

            for (auto const& pair : header)
            {
                if (pair.Key() == L"message")
                {
                    panel.Children().Append(MakeInfoBar(winrt::hstring{ JsonValueText(pair.Value()) }, controls::InfoBarSeverity::Warning));
                    continue;
                }

                auto const r = AddRow(rows);
                rows.RowDefinitions().GetAt(static_cast<uint32_t>(r)).MinHeight(26);

                controls::Border divider{};
                divider.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 0, 0, 1));
                divider.BorderBrush(Brush(L"ControlStrokeColorDefaultBrush"));
                divider.IsHitTestVisible(false);
                AddCell(rows, divider, r, 0, 2);

                AddCell(rows, MakeMono(pair.Key(), 12, L"TextFillColorSecondaryBrush"), r, 0);

                auto value = MakeLabel(winrt::hstring{ JsonValueText(pair.Value()) }, 12);
                value.TextWrapping(xaml::TextWrapping::NoWrap);
                value.TextTrimming(xaml::TextTrimming::CharacterEllipsis);

                if (pair.Key() == L"status" && pair.Value().ValueType() == json::JsonValueType::Number)
                {
                    if (auto const meaning = TryGetString(std::format(L"CiPeStatus_{}", static_cast<int32_t>(pair.Value().GetNumber()))); !meaning.empty())
                    {
                        winrt::Microsoft::UI::Xaml::Documents::Run dim{};
                        dim.Text(winrt::hstring{ L"   " + meaning });
                        dim.Foreground(Brush(L"TextFillColorTertiaryBrush"));
                        value.Inlines().Append(dim);
                    }
                }

                AddCell(rows, value, r, 1);
            }

            panel.Children().Append(rows);
        }

        auto const resourceName = askedHeader != nullptr ? JsonString(askedHeader, L"resource") : JsonString(header, L"resource");
        auto const definition = resourceName.empty() ? nullptr : m_catalog.FindResource(std::wstring_view{ resourceName });
        auto const body = ci::DecodePropertyBody(header, m_conversation->JoinedBody(row));

        if (definition == nullptr || body.Json == nullptr)
        {
            return panel;
        }

        auto title = MakeLabel(winrt::hstring{ UpperCase(m_catalog.Title(definition->Title, definition->TitleResource)) }, 11, L"TextFillColorTertiaryBrush");
        title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        title.CharacterSpacing(40);
        title.Margin(xaml::ThicknessHelper::FromLengths(0, 8, 0, 0));
        panel.Children().Append(title);

        if (definition->View == ci::ResourceView::Properties && body.Json.ValueType() == json::JsonValueType::Object)
        {
            auto const object = body.Json.GetObject();

            controls::Grid grid{};
            grid.ColumnSpacing(10);
            grid.RowSpacing(2);
            controls::ColumnDefinition left{};
            left.Width(xaml::GridLengthHelper::FromPixels(190));
            grid.ColumnDefinitions().Append(left);
            grid.ColumnDefinitions().Append(controls::ColumnDefinition{});

            for (auto const& column : definition->Columns)
            {
                auto const value = object.TryLookup(column.Path);

                if (value == nullptr && column.Optional)
                {
                    continue;
                }

                auto const r = AddRow(grid);
                AddCell(grid, MakeLabel(winrt::hstring{ m_catalog.Title(column.Title, column.TitleResource) }, 12, L"TextFillColorSecondaryBrush"), r, 0);

                auto text = value == nullptr ? std::wstring{ res::GetString(L"CiNotSent") } : JsonValueText(value);

                if (!column.BytesFrom.empty())
                {
                    if (auto const bytes = object.TryLookup(column.BytesFrom); bytes != nullptr)
                    {
                        text += L"  (" + JsonValueText(bytes) + L")";
                    }
                }

                AddCell(grid, MakeLabel(winrt::hstring{ text }, 12), r, 1);
            }

            panel.Children().Append(grid);

            // the same device should give the same numbers both ways
            if (std::find(definition->Checks.begin(), definition->Checks.end(), L"matchesDiscoveryIdentity") != definition->Checks.end())
            {
                if (auto const device = FindDevice(first->Decoded.SourceMuid))
                {
                    auto numbers = [&](wchar_t const* key)
                    {
                        std::vector<uint8_t> result{};
                        auto const value = object.TryLookup(key);

                        if (value != nullptr && value.ValueType() == json::JsonValueType::Array)
                        {
                            for (auto const& item : value.GetArray())
                            {
                                result.push_back(item.ValueType() == json::JsonValueType::Number ? static_cast<uint8_t>(item.GetNumber()) : 0xFF);
                            }
                        }

                        return result;
                    };

                    std::vector<uint8_t> const family{ static_cast<uint8_t>(device->Family & 0x7F), static_cast<uint8_t>((device->Family >> 7) & 0x7F) };
                    std::vector<uint8_t> const model{ static_cast<uint8_t>(device->Model & 0x7F), static_cast<uint8_t>((device->Model >> 7) & 0x7F) };
                    bool const matches = numbers(L"manufacturerId") == device->Manufacturer && numbers(L"familyId") == family && numbers(L"modelId") == model;

                    panel.Children().Append(MakeInfoBar(res::GetString(matches ? L"CiDeviceInfoMatches" : L"CiDeviceInfoDiffers"),
                        matches ? controls::InfoBarSeverity::Success : controls::InfoBarSeverity::Warning));
                }
            }
        }
        else if (definition->View == ci::ResourceView::Table && body.Json.ValueType() == json::JsonValueType::Array)
        {
            auto const items = body.Json.GetArray();

            controls::Grid grid{};
            grid.ColumnSpacing(12);
            grid.RowSpacing(2);

            for (size_t i = 0; i < definition->Columns.size(); i++)
            {
                controls::ColumnDefinition column{};
                column.Width(i == 0 ? xaml::GridLengthHelper::FromValueAndType(2, xaml::GridUnitType::Star) : xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                grid.ColumnDefinitions().Append(column);
            }

            auto const head = AddRow(grid);

            for (size_t i = 0; i < definition->Columns.size(); i++)
            {
                auto label = MakeLabel(winrt::hstring{ m_catalog.Title(definition->Columns[i].Title, definition->Columns[i].TitleResource) }, 12, L"TextFillColorTertiaryBrush");
                AddCell(grid, label, head, static_cast<int32_t>(i));
            }

            uint32_t shown{ 0 };

            for (auto const& item : items)
            {
                // a very long list is shown in part; the JSON tab has all of it
                if (++shown > 500 || item.ValueType() != json::JsonValueType::Object)
                {
                    break;
                }

                auto const object = item.GetObject();
                auto const r = AddRow(grid);

                for (size_t i = 0; i < definition->Columns.size(); i++)
                {
                    auto const& column = definition->Columns[i];
                    auto const value = object.TryLookup(column.Path);
                    // a default is JSON text in the catalog, so false reads "No" like a real false does
                    json::JsonValue fallback{ nullptr };
                    auto const text = value != nullptr ? JsonValueText(value)
                        : column.Default.empty() ? std::wstring{}
                        : json::JsonValue::TryParse(winrt::hstring{ column.Default }, fallback) ? JsonValueText(fallback) : column.Default;
                    auto cell = MakeLabel(winrt::hstring{ text }, 12);
                    cell.TextWrapping(xaml::TextWrapping::NoWrap);
                    cell.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    AddCell(grid, cell, r, static_cast<int32_t>(i));
                }
            }

            panel.Children().Append(MakeLabel(res::FormatString(L"CiResourceItemsFormat", static_cast<int32_t>(items.Size())), 11, L"TextFillColorSecondaryBrush"));
            panel.Children().Append(grid);
        }

        return panel;
    }

    _Use_decl_annotations_
    std::vector<winrt::hstring> CiPage::ProblemsFor(ci::ConversationRow const& row) const
    {
        std::vector<winrt::hstring> problems{};

        auto fieldTitle = [&](ci::DecodedMessage const& decoded, std::wstring const& id) -> std::wstring
        {
            auto const field = decoded.Find(id);
            return field != nullptr && field->Definition != nullptr ? FieldTitle(*field->Definition) : id;
        };

        for (auto const number : row.Messages)
        {
            auto const message = m_conversation->Message(number);

            if (message == nullptr)
            {
                continue;
            }

            for (auto const& problem : message->Decoded.Problems)
            {
                switch (problem.Kind)
                {
                case ci::DecodeProblemKind::UnknownMessage:
                    problems.push_back(res::FormatString(L"CiProblemUnknownMessage", std::format(L"0x{:02X}", message->Decoded.SubId2)));
                    break;
                case ci::DecodeProblemKind::LengthPastEnd:
                    problems.push_back(res::FormatString(L"CiProblemLengthPastEnd", fieldTitle(message->Decoded, problem.FieldId), static_cast<int32_t>(problem.Expected), static_cast<int32_t>(problem.Actual)));
                    break;
                case ci::DecodeProblemKind::FieldPastEnd:
                case ci::DecodeProblemKind::TooShort:
                    problems.push_back(res::FormatString(L"CiProblemFieldPastEnd", fieldTitle(message->Decoded, problem.FieldId)));
                    break;
                case ci::DecodeProblemKind::ExtraBytes:
                    problems.push_back(res::FormatString(L"CiProblemExtraBytes", static_cast<int32_t>(problem.Actual)));
                    break;
                case ci::DecodeProblemKind::NotSevenBit:
                    problems.push_back(res::FormatString(L"CiProblemNotSevenBit", fieldTitle(message->Decoded, problem.FieldId)));
                    break;
                case ci::DecodeProblemKind::NotJson:
                    problems.push_back(res::FormatString(L"CiProblemNotJson", fieldTitle(message->Decoded, problem.FieldId)));
                    break;
                case ci::DecodeProblemKind::NewerVersion:
                    problems.push_back(res::FormatString(L"CiProblemNewerVersion", static_cast<int32_t>(message->Decoded.Version)));
                    break;
                default:
                    break;
                }
            }

            for (auto const& problem : message->PacketProblems)
            {
                auto const key = problem.Kind == midiapp::SysEx7ProblemKind::NoStart ? L"CiPacketNoStart"
                    : problem.Kind == midiapp::SysEx7ProblemKind::StartedAgain ? L"CiPacketStartedAgain"
                    : problem.Kind == midiapp::SysEx7ProblemKind::Interrupted ? L"CiPacketInterrupted"
                    : problem.Kind == midiapp::SysEx7ProblemKind::NotSevenBit ? L"CiPacketNotSevenBit"
                    : problem.Kind == midiapp::SysEx7ProblemKind::TooLong ? L"CiPacketTooLong"
                    : L"CiPacketBadHeader";

                problems.push_back(res::FormatString(key, static_cast<int32_t>(problem.PacketIndex) + 1));
            }
        }

        if (!row.MissingChunks.empty())
        {
            std::wstring missing{};

            for (auto const chunk : row.MissingChunks)
            {
                if (!missing.empty()) missing += L", ";
                missing += std::to_wstring(chunk);
            }

            problems.push_back(res::FormatString(L"CiProblemMissingChunks", missing));
        }

        if (row.ChunksOutOfOrder)
        {
            problems.push_back(res::GetString(L"CiProblemChunksOutOfOrder"));
        }

        if (row.State == ci::RowState::NoReply)
        {
            problems.push_back(res::FormatString(L"CiProblemNoReply", static_cast<int32_t>(AppSettings::Current().CiReplyTimeoutMilliseconds() / 1000)));
        }

        if (row.Guessed)
        {
            problems.push_back(res::GetString(L"CiProblemGuessed"));
        }

        return problems;
    }

    _Use_decl_annotations_
    std::wstring CiPage::MessageJson(ci::ConversationMessage const& message) const
    {
        json::JsonObject root{};
        auto const& decoded = message.Decoded;

        root.Insert(L"direction", json::JsonValue::CreateStringValue(message.Direction == ci::MessageDirection::Sent ? L"sent" : L"received"));
        root.Insert(L"group", json::JsonValue::CreateNumberValue(static_cast<double>(message.Group) + 1));
        root.Insert(L"timestamp", json::JsonValue::CreateNumberValue(static_cast<double>(message.Timestamp)));

        json::JsonObject type{};
        type.Insert(L"subId2", json::JsonValue::CreateStringValue(std::format(L"0x{:02X}", decoded.SubId2)));
        type.Insert(L"id", json::JsonValue::CreateStringValue(decoded.Definition != nullptr ? decoded.Definition->Id : L""));
        root.Insert(L"messageType", type);

        if (auto const row = m_conversation->Row(message.Row); row != nullptr && row->Answers != 0)
        {
            root.Insert(L"answers", json::JsonValue::CreateNumberValue(row->Answers));
        }

        json::JsonArray fields{};

        std::function<json::JsonObject(ci::DecodedField const&)> fieldJson = [&](ci::DecodedField const& field)
        {
            json::JsonObject item{};
            item.Insert(L"field", json::JsonValue::CreateStringValue(field.Id()));

            if (!field.Present)
            {
                item.Insert(L"present", json::JsonValue::CreateBooleanValue(false));
                return item;
            }

            item.Insert(L"offset", json::JsonValue::CreateNumberValue(field.Offset + 1));
            item.Insert(L"bytes", json::JsonValue::CreateStringValue(ci::HexBytes(decoded.BytesOf(field))));

            if (field.HasNumber && field.Definition != nullptr && field.Definition->Type != ci::FieldType::List)
            {
                item.Insert(L"value", json::JsonValue::CreateNumberValue(static_cast<double>(field.Number)));
            }
            else if (!field.Text.empty())
            {
                item.Insert(L"text", json::JsonValue::CreateStringValue(field.Text));
            }

            // what the value means, such as the manufacturer's name
            if (field.Definition != nullptr && field.Definition->Type != ci::FieldType::List && field.Definition->Type != ci::FieldType::Json && field.Definition->Type != ci::FieldType::PropertyBody)
            {
                std::wstring meaning{};
                ValueText(decoded, field, meaning);

                if (!meaning.empty())
                {
                    item.Insert(L"meaning", json::JsonValue::CreateStringValue(meaning));
                }
            }

            if (!field.Items.empty())
            {
                json::JsonArray items{};

                for (auto const& child : field.Items)
                {
                    items.Append(fieldJson(child));
                }

                item.Insert(L"items", items);
            }

            return item;
        };

        for (auto const* list : { &decoded.Header, &decoded.Fields })
        {
            for (auto const& field : *list)
            {
                fields.Append(fieldJson(field));
            }
        }

        root.Insert(L"fields", fields);

        std::vector<uint8_t> sysEx{ 0xF0 };
        sysEx.insert(sysEx.end(), decoded.Payload.begin(), decoded.Payload.end());
        sysEx.push_back(0xF7);
        root.Insert(L"sysex", json::JsonValue::CreateStringValue(ci::HexBytes(sysEx)));

        json::JsonArray ump{};

        for (auto const& packet : message.Packets)
        {
            ump.Append(json::JsonValue::CreateStringValue(std::format(L"{:08X} {:08X}", packet.Word0, packet.Word1)));
        }

        root.Insert(L"ump", ump);

        return std::wstring{ root.Stringify() };
    }

    _Use_decl_annotations_
    xaml::UIElement CiPage::JsonView(ci::ConversationRow const& row)
    {
        controls::StackPanel panel{};
        panel.Spacing(8);

        // one Copy and one Save, for everything on the tab as one JSON document
        controls::Grid top{};
        top.ColumnSpacing(8);
        top.ColumnDefinitions().Append(controls::ColumnDefinition{});
        for (int i = 0; i < 2; i++)
        {
            controls::ColumnDefinition auto_{};
            auto_.Width(xaml::GridLengthHelper::Auto());
            top.ColumnDefinitions().Append(auto_);
        }

        top.Children().Append(MakeSegmented(res::GetString(L"CiJsonShowAs"), { res::GetString(L"CiJsonFormatted"), res::GetString(L"CiJsonAsSent") }, m_showAsSent ? 1 : 0,
            [this](size_t chosen)
            {
                m_showAsSent = chosen == 1;
                ShowTab();
            }));

        auto copy = MakeSmallButton(res::GetString(L"CiCopy"), L"\uE8C8");
        auto save = MakeSmallButton(res::GetString(L"CiSave"), L"\uE74E");
        controls::ToolTipService::SetToolTip(copy, winrt::box_value(res::GetString(L"CiJsonCopyAllTip")));
        controls::ToolTipService::SetToolTip(save, winrt::box_value(res::GetString(L"CiJsonSaveAllTip")));
        controls::Grid::SetColumn(copy, 1);
        controls::Grid::SetColumn(save, 2);
        top.Children().Append(copy);
        top.Children().Append(save);
        panel.Children().Append(top);

        auto format = [&](std::wstring const& text) { return m_showAsSent ? text : ci::PrettyJson(text); };

        // what Copy and Save hand over
        json::JsonObject document{};

        auto addBlock = [&](winrt::hstring const& title, std::wstring const& text, winrt::hstring const& note, bool json)
        {
            panel.Children().Append(MakeBlockTitle(title, {}));

            if (!note.empty())
            {
                panel.Children().Append(MakeLabel(note, 11, L"TextFillColorSecondaryBrush"));
            }

            auto shown = text.size() > 200000 ? text.substr(0, 200000) + L"\n\u2026" : text;
            panel.Children().Append(MakeCodeBlock(winrt::hstring{ shown }, json));
        };

        auto const first = m_conversation->FirstMessage(row);

        if (first != nullptr && first->Decoded.Definition != nullptr && first->Decoded.Definition->Category == ci::MessageCategory::PropertyExchange)
        {
            auto const headerText = m_conversation->HeaderText(row);

            if (!headerText.empty())
            {
                addBlock(res::GetString(L"CiJsonHeader"), format(headerText), {}, true);

                json::JsonValue header{ nullptr };
                document.Insert(L"header", json::JsonValue::TryParse(winrt::hstring{ headerText }, header) ? header : json::JsonValue::CreateStringValue(headerText));
            }

            auto const body = ci::DecodePropertyBody(m_conversation->Header(row), m_conversation->JoinedBody(row));

            if (!body.Bytes.empty())
            {
                auto const encoding = body.Encoding == ci::PropertyBodyEncoding::Mcoded7 ? L"Mcoded7"
                    : body.Encoding == ci::PropertyBodyEncoding::ZlibMcoded7 ? L"zlib+Mcoded7"
                    : body.Encoding == ci::PropertyBodyEncoding::Other ? L"?" : nullptr;

                winrt::hstring note = res::FormatString(L"CiJsonBodyNoteFormat", GroupedNumber(body.Bytes.size()),
                    encoding != nullptr ? std::wstring{ encoding } : std::wstring{ res::GetString(L"CiEncodingNone") });

                if (!body.Decoded)
                {
                    note = note + L" " + res::GetString(L"CiJsonBodyNotDecoded");
                }
                else if (body.Json == nullptr && !body.Text.empty())
                {
                    note = note + L" " + res::GetString(L"CiJsonBodyNotJson");
                }

                addBlock(res::GetString(L"CiJsonBody"), body.Text.empty() ? ci::HexBytes(body.Bytes) : (body.Json != nullptr ? format(body.Text) : body.Text), note, body.Json != nullptr);

                if (body.Json != nullptr)
                {
                    document.Insert(L"body", body.Json);
                }
                else
                {
                    document.Insert(L"bodyText", json::JsonValue::CreateStringValue(body.Text.empty() ? ci::HexBytes(body.Bytes) : body.Text));
                }
            }
        }

        std::wstring whole{};

        for (auto const number : row.Messages)
        {
            if (auto const message = m_conversation->Message(number))
            {
                whole += (whole.empty() ? L"" : L",\n") + MessageJson(*message);
            }
        }

        if (row.Messages.size() > 1)
        {
            whole = L"[" + whole + L"]";
        }

        addBlock(res::GetString(L"CiJsonWholeMessage"), format(whole), res::GetString(L"CiJsonWholeMessageNote"), true);

        json::JsonValue messages{ nullptr };

        if (json::JsonValue::TryParse(winrt::hstring{ row.Messages.size() > 1 ? whole : L"[" + whole + L"]" }, messages))
        {
            document.Insert(L"messages", messages);
        }

        auto const all = format(std::wstring{ document.Stringify() });
        copy.Click([all](auto&&, auto&&) { CopyText(all); });
        save.Click([this, all, name = std::wstring{ RowTitle(row) }](auto&&, auto&&) { SaveJson(all, name); });
        return panel;
    }

    _Use_decl_annotations_
    xaml::UIElement CiPage::SysExView(ci::ConversationRow const& row)
    {
        controls::StackPanel panel{};
        panel.Spacing(10);

        controls::StackPanel choices{};
        choices.Orientation(controls::Orientation::Horizontal);
        choices.Spacing(12);
        choices.Children().Append(MakeSegmented(res::GetString(L"CiSysExShowAs"), { res::GetString(L"CiSysExHex"), res::GetString(L"CiSysExDecimal") }, m_sysExDecimal ? 1 : 0,
            [this](size_t chosen)
            {
                m_sysExDecimal = chosen == 1;
                ShowTab();
            }));
        choices.Children().Append(MakeSegmented(res::GetString(L"CiSysExFraming"), { res::GetString(L"CiSysExWithFraming"), res::GetString(L"CiSysExWithoutFraming") }, m_sysExWithoutFraming ? 1 : 0,
            [this](size_t chosen)
            {
                m_sysExWithoutFraming = chosen == 1;
                ShowTab();
            }));
        panel.Children().Append(choices);

        // names the field under the pointer
        controls::InfoBar pointed{};
        pointed.IsOpen(true);
        pointed.IsClosable(false);
        pointed.Severity(controls::InfoBarSeverity::Informational);
        pointed.Message(res::GetString(L"CiSysExPointerHint"));
        panel.Children().Append(pointed);

        // what the colors mean
        // a colored square and a plain label for each kind, wrapping when the panel is narrow
        controls::VariableSizedWrapGrid legend{};
        legend.Orientation(controls::Orientation::Horizontal);
        legend.ItemWidth(160);
        legend.ItemHeight(20);

        struct Entry { ci::FieldKind Kind; wchar_t const* Key; };

        for (auto const& entry : { Entry{ ci::FieldKind::Frame, L"CiKindFrame" }, Entry{ ci::FieldKind::Address, L"CiKindAddress" }, Entry{ ci::FieldKind::Muid, L"CiKindMuid" },
                                   Entry{ ci::FieldKind::Identity, L"CiKindIdentity" }, Entry{ ci::FieldKind::Value, L"CiKindValue" }, Entry{ ci::FieldKind::Json, L"CiKindJson" },
                                   Entry{ ci::FieldKind::Body, L"CiKindBody" } })
        {
            controls::StackPanel key{};
            key.Orientation(controls::Orientation::Horizontal);
            key.Spacing(6);

            xaml::Shapes::Rectangle swatch{};
            swatch.Width(8);
            swatch.Height(8);
            swatch.RadiusX(2);
            swatch.RadiusY(2);
            swatch.Fill(Brush(KindBrushKey(entry.Kind)));
            swatch.VerticalAlignment(xaml::VerticalAlignment::Center);
            key.Children().Append(swatch);
            key.Children().Append(MakeLabel(res::GetString(entry.Key), 11, L"TextFillColorSecondaryBrush"));
            legend.Children().Append(key);
        }

        // Every byte is a text block of its own, so a long reply in many chunks would build tens of
        // thousands of them and stall the window. The tab draws this many at most; Save .syx and
        // Copy still have everything.
        constexpr size_t MaximumBytesDrawn{ 2048 };
        size_t bytesLeft{ MaximumBytesDrawn };
        size_t messagesLeft{ row.Messages.size() };
        bool legendShown{ false };

        for (auto const number : row.Messages)
        {
            if (bytesLeft == 0)
            {
                panel.Children().Append(MakeInfoBar(res::FormatString(L"CiSysExMoreChunksFormat", static_cast<int32_t>(messagesLeft)), controls::InfoBarSeverity::Informational));
                break;
            }

            --messagesLeft;
            auto const message = m_conversation->Message(number);

            if (message == nullptr)
            {
                continue;
            }

            auto const& decoded = message->Decoded;

            // what each byte belongs to, counted from F0
            std::vector<ci::FieldKind> kinds(decoded.Payload.size() + 2, ci::FieldKind::Body);
            std::vector<bool> lit(decoded.Payload.size() + 2, false);

            // for each byte, the words that describe the field it belongs to
            std::vector<uint32_t> owner(decoded.Payload.size() + 2, UINT32_MAX);
            std::vector<winrt::hstring> descriptions{};
            kinds.front() = ci::FieldKind::Frame;
            kinds.back() = ci::FieldKind::Frame;

            std::function<void(ci::DecodedField const&, bool)> mark = [&](ci::DecodedField const& field, bool highlight)
            {
                if (field.Definition == nullptr || !field.Present)
                {
                    return;
                }

                bool const isLit = highlight || field.Id() == m_highlightField;

                std::wstring meaning{};
                auto value = ValueText(decoded, field, meaning);
                auto said = meaning.empty() ? value : meaning;

                if (said.size() > 120)
                {
                    said = said.substr(0, 120) + L"\u2026";
                }

                auto const description = static_cast<uint32_t>(descriptions.size());
                descriptions.push_back(res::FormatString(L"CiSysExByteFormat", FieldTitle(*field.Definition),
                    static_cast<int32_t>(field.Offset) + 1, static_cast<int32_t>(field.Offset + field.Length), said));

                for (uint32_t i = 0; i < field.Length && field.Offset + i + 1 < kinds.size(); i++)
                {
                    kinds[field.Offset + i + 1] = field.Definition->Kind;
                    lit[field.Offset + i + 1] = lit[field.Offset + i + 1] || isLit;
                    owner[field.Offset + i + 1] = description;
                }

                for (auto const& item : field.Items)
                {
                    mark(item, isLit);
                }
            };

            for (auto const* list : { &decoded.Header, &decoded.Fields })
            {
                for (auto const& field : *list)
                {
                    mark(field, false);
                }
            }

            std::vector<uint8_t> bytes{ 0xF0 };
            bytes.insert(bytes.end(), decoded.Payload.begin(), decoded.Payload.end());
            bytes.push_back(0xF7);

            auto copy = MakeSmallButton(res::GetString(L"CiCopy"), L"\uE8C8");
            // Copy takes what's shown; Save .syx and the Messages page always need F0 and F7
            auto const shownBytes = m_sysExWithoutFraming ? std::vector<uint8_t>(bytes.begin() + 1, bytes.end() - 1) : bytes;
            copy.Click([text = ci::HexBytes(shownBytes)](auto&&, auto&&) { CopyText(text); });

            auto edit = MakeSmallButton(res::GetString(L"CiEditOnMessagesPage"), L"\uE70F");
            edit.Click([this, text = ci::HexBytes(bytes)](auto&&, auto&&) { if (m_host.EditOnMessagesPage) m_host.EditOnMessagesPage(text, false); });

            auto save = MakeSmallButton(res::GetString(L"CiSaveSysEx"), L"\uE74E");
            save.Click([this, bytes](auto&&, auto&&) { SaveSysEx(bytes); });

            auto const title = row.Messages.size() > 1
                ? res::FormatString(L"CiChunkHeadingFormat", static_cast<int32_t>(decoded.Number(L"chunkNumber").value_or(0)), static_cast<int32_t>(decoded.Number(L"chunkCount").value_or(0)))
                : res::FormatString(L"CiBytesCountFormat", static_cast<int32_t>(bytes.size()));

            panel.Children().Append(MakeBlockTitle(title, { copy, save, edit }));

            controls::Grid grid{};
            grid.ColumnSpacing(2);
            grid.RowSpacing(2);

            controls::ColumnDefinition offsetColumn{};
            offsetColumn.Width(xaml::GridLengthHelper::FromPixels(44));
            grid.ColumnDefinitions().Append(offsetColumn);

            // sixteen bytes to a row when they fit the pane, else eight, so no row is cut off
            constexpr double OffsetWidth{ 44 };
            constexpr double CellWidth{ 30 };
            auto const room = m_controls.InspectorContent.ActualWidth() - 24;
            uint32_t const perRow = room <= 0 || room >= OffsetWidth + 16 * (CellWidth + 2) ? 16u : 8u;

            for (uint32_t i = 0; i < perRow; i++)
            {
                controls::ColumnDefinition column{};
                column.Width(xaml::GridLengthHelper::FromPixels(30));
                grid.ColumnDefinitions().Append(column);
            }

            // without F0 and F7 the bytes are just what's between them, counted from 0
            size_t const first = m_sysExWithoutFraming ? 1 : 0;
            size_t const count = bytes.size() - (m_sysExWithoutFraming ? 2 : 0);

            // a long body is shown in part; the JSON tab has the text
            auto const shown = std::min<size_t>(count, bytesLeft);
            bytesLeft -= shown;

            for (size_t place = 0; place < shown; place++)
            {
                auto const i = first + place;

                if (place % perRow == 0)
                {
                    auto const r = AddRow(grid);
                    AddCell(grid, MakeMono(winrt::hstring{ std::format(L"{:04X}", place) }, 11, L"TextFillColorTertiaryBrush"), r, 0);
                }

                auto const r = static_cast<int32_t>(place / perRow);
                auto cell = MakeMono(winrt::hstring{ m_sysExDecimal ? std::format(L"{}", bytes[i]) : std::format(L"{:02X}", bytes[i]) }, 14, KindBrushKey(kinds[i]));
                cell.IsTextSelectionEnabled(false);
                cell.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                if (owner[i] < descriptions.size())
                {
                    cell.PointerEntered([pointed, text = descriptions[owner[i]]](auto&&, auto&&) { pointed.Message(text); });
                }

                if (lit[i])
                {
                    controls::Border highlight{};
                    highlight.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(3));
                    highlight.Background(Brush(L"AccentFillColorSelectedTextBackgroundBrush"));
                    cell.Foreground(Brush(L"TextOnAccentFillColorSelectedTextBrush"));
                    highlight.Child(cell);
                    AddCell(grid, highlight, r, static_cast<int32_t>(place % perRow) + 1);
                }
                else
                {
                    AddCell(grid, cell, r, static_cast<int32_t>(place % perRow) + 1);
                }
            }

            // sixteen bytes to a row; a narrow pane scrolls sideways rather than cutting the row off
            controls::ScrollViewer gridScroller{};
            gridScroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
            gridScroller.HorizontalScrollMode(controls::ScrollMode::Auto);
            gridScroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            gridScroller.VerticalScrollMode(controls::ScrollMode::Disabled);
            gridScroller.Content(grid);
            panel.Children().Append(gridScroller);

            if (shown < count)
            {
                panel.Children().Append(MakeLabel(res::FormatString(L"CiBytesNotShownFormat", static_cast<int32_t>(count - shown)), 11, L"TextFillColorSecondaryBrush"));
            }

            // what the colors mean, right under the first message's bytes. A flag, not Parent():
            // an element added to a panel that isn't on screen yet has no parent to ask about.
            if (!legendShown)
            {
                legendShown = true;
                panel.Children().Append(legend);
            }

            // the fields that hold text, such as a Property Exchange header and body. Any run of
            // readable bytes would also catch MUIDs and numbers that happen to look like letters.
            std::vector<std::wstring> texts{};

            for (auto const& field : decoded.Fields)
            {
                if (field.Definition == nullptr || !field.Present || texts.size() >= 20)
                {
                    continue;
                }

                auto const type = field.Definition->Type;

                if (type == ci::FieldType::Text || type == ci::FieldType::Json || type == ci::FieldType::PropertyBody)
                {
                    std::wstring text{};

                    for (auto const b : decoded.BytesOf(field))
                    {
                        text.push_back(b >= 0x20 && b < 0x7F ? static_cast<wchar_t>(b) : L'.');
                    }

                    if (!text.empty())
                    {
                        texts.push_back(text.size() > 300 ? text.substr(0, 300) + L"\u2026" : text);
                    }
                }
            }

            auto textHeading = MakeLabel(res::GetString(L"CiSysExTextHeading"), 12, L"TextFillColorSecondaryBrush");
            textHeading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            textHeading.Margin(xaml::ThicknessHelper::FromLengths(0, 6, 0, 0));
            panel.Children().Append(textHeading);

            if (texts.empty())
            {
                panel.Children().Append(MakeLabel(res::GetString(L"CiSysExTextNone"), 12, L"TextFillColorSecondaryBrush"));
            }

            for (auto const& text : texts)
            {
                auto line = MakeMono(winrt::hstring{ text }, 12);
                line.TextWrapping(xaml::TextWrapping::NoWrap);
                line.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                panel.Children().Append(line);
            }
        }


        if (!m_highlightField.empty())
        {
            panel.Children().Append(MakeLabel(res::GetString(L"CiSysExHighlightNote"), 11, L"TextFillColorSecondaryBrush"));
        }

        return panel;
    }

    _Use_decl_annotations_
    xaml::UIElement CiPage::UmpView(ci::ConversationRow const& row)
    {
        controls::StackPanel panel{};
        panel.Spacing(10);

        // about the 4096 bytes the SysEx tab shows; a 1 MB message would be 175,000 rows
        constexpr uint32_t MaximumPacketRows{ 700 };
        uint32_t rowsLeft{ MaximumPacketRows };

        for (auto const number : row.Messages)
        {
            auto const message = m_conversation->Message(number);

            if (message == nullptr || message->Packets.empty())
            {
                continue;
            }

            std::wstring words{};

            for (auto const& packet : message->Packets)
            {
                words += std::format(L"{:08X} {:08X}\n", packet.Word0, packet.Word1);
            }

            auto copy = MakeSmallButton(res::GetString(L"CiCopy"), L"\uE8C8");
            copy.Click([words](auto&&, auto&&) { CopyText(words); });

            auto edit = MakeSmallButton(res::GetString(L"CiEditOnMessagesPage"), L"\uE70F");
            edit.Click([this, words](auto&&, auto&&) { if (m_host.EditOnMessagesPage) m_host.EditOnMessagesPage(words, true); });

            auto const title = message->Direction == ci::MessageDirection::Sent ? res::GetString(L"CiUmpAsSent") : res::GetString(L"CiUmpAsReceived");
            panel.Children().Append(MakeBlockTitle(title, { copy, edit }));

            controls::Grid grid{};
            grid.ColumnSpacing(10);
            grid.RowSpacing(3);

            for (auto const width : { 30.0, 84.0, 84.0, -1.0 })
            {
                controls::ColumnDefinition column{};
                column.Width(width < 0 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::FromPixels(width));
                grid.ColumnDefinitions().Append(column);
            }

            uint32_t index{ 0 };

            auto const headings = AddRow(grid);

            for (auto const& [column, key] : { std::pair{ 0, L"CiUmpNumber" }, std::pair{ 1, L"CiUmpWord1" }, std::pair{ 2, L"CiUmpWord2" }, std::pair{ 3, L"CiUmpMeaning" } })
            {
                AddCell(grid, MakeLabel(res::GetString(key), 11, L"TextFillColorTertiaryBrush"), headings, column);
            }

            for (auto const& packet : message->Packets)
            {
                if (rowsLeft == 0)
                {
                    break;
                }

                rowsLeft--;
                auto const r = AddRow(grid);
                auto const status = (packet.Word0 >> 20) & 0x0F;
                auto const count = (packet.Word0 >> 16) & 0x0F;

                uint8_t const bytes[6]{ static_cast<uint8_t>(packet.Word0 >> 8), static_cast<uint8_t>(packet.Word0), static_cast<uint8_t>(packet.Word1 >> 24),
                                        static_cast<uint8_t>(packet.Word1 >> 16), static_cast<uint8_t>(packet.Word1 >> 8), static_cast<uint8_t>(packet.Word1) };

                auto const statusKey = status == 0 ? L"CiUmpComplete" : status == 1 ? L"CiUmpStart" : status == 2 ? L"CiUmpContinue" : status == 3 ? L"CiUmpEnd" : L"CiUmpBadStatus";

                AddCell(grid, MakeLabel(winrt::hstring{ std::to_wstring(++index) }, 11, L"TextFillColorTertiaryBrush"), r, 0);
                AddCell(grid, MakeMono(winrt::hstring{ std::format(L"{:08X}", packet.Word0) }, 12), r, 1);
                AddCell(grid, MakeMono(winrt::hstring{ std::format(L"{:08X}", packet.Word1) }, 12), r, 2);
                AddCell(grid, MakeLabel(res::FormatString(count == 1 ? L"CiUmpPacketOneFormat" : L"CiUmpPacketFormat", res::GetString(statusKey), static_cast<int32_t>((packet.Word0 >> 24) & 0x0F) + 1,
                    static_cast<int32_t>(count), ci::HexBytes(std::span<uint8_t const>{ bytes, std::min<size_t>(count, 6) })), 11, L"TextFillColorSecondaryBrush"), r, 3);
            }

            panel.Children().Append(grid);

            if (index < message->Packets.size())
            {
                panel.Children().Append(MakeLabel(res::FormatString(L"CiUmpNotShownFormat", static_cast<int32_t>(message->Packets.size() - index)), 12, L"TextFillColorSecondaryBrush"));
            }

            if (message->Direction == ci::MessageDirection::Received && !message->Packets.empty())
            {
                auto const first = message->Packets.front().Timestamp;
                auto const last = message->Packets.back().Timestamp;
                auto const ticks = static_cast<double>(TicksPerMillisecond());
                auto const milliseconds = last >= first ? static_cast<double>(last - first) / ticks : 0.0;

                if (message->PacketProblems.empty() && message->Complete)
                {
                    panel.Children().Append(MakeInfoBar(res::FormatString(L"CiUmpArrivedFormat", std::format(L"{:.2f}", milliseconds), GroupedNumber(message->Packets.size())),
                        controls::InfoBarSeverity::Success));
                }

                // when each packet came, and how long after the request went out
                uint64_t asked{ 0 };

                if (row.Answers != 0)
                {
                    if (auto const request = m_conversation->Row(row.Answers))
                    {
                        asked = request->FirstTimestamp;
                    }
                }

                auto heading = MakeLabel(res::GetString(L"CiUmpTimingHeading"), 12, L"TextFillColorSecondaryBrush");
                heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                panel.Children().Append(heading);

                controls::Grid timing{};
                timing.ColumnSpacing(16);
                timing.RowSpacing(2);

                for (int i = 0; i < 3; i++)
                {
                    controls::ColumnDefinition column{};
                    column.Width(xaml::GridLengthHelper::Auto());
                    timing.ColumnDefinitions().Append(column);
                }

                auto const timingHeadings = AddRow(timing);
                AddCell(timing, MakeLabel(res::GetString(L"CiUmpPacket"), 11, L"TextFillColorTertiaryBrush"), timingHeadings, 0);
                AddCell(timing, MakeLabel(res::GetString(L"CiUmpTimestamp"), 11, L"TextFillColorTertiaryBrush"), timingHeadings, 1);

                if (asked != 0)
                {
                    AddCell(timing, MakeLabel(res::GetString(L"CiUmpSinceRequest"), 11, L"TextFillColorTertiaryBrush"), timingHeadings, 2);
                }

                uint32_t packetNumber{ 0 };
                bool gapShown{ false };
                bool const shortList = message->Packets.size() <= 6;

                for (auto const& packet : message->Packets)
                {
                    // the first and last few tell the story; a long message would bury the page
                    ++packetNumber;

                    if (!shortList && packetNumber > 3 && packetNumber + 2 <= message->Packets.size())
                    {
                        // say that some were left out, once
                        if (!gapShown)
                        {
                            gapShown = true;
                            AddCell(timing, MakeLabel(L"\u2026", 12, L"TextFillColorTertiaryBrush"), AddRow(timing), 0);
                        }

                        continue;
                    }

                    auto const r = AddRow(timing);
                    AddCell(timing, MakeMono(winrt::hstring{ std::to_wstring(packetNumber) }, 11, L"TextFillColorSecondaryBrush"), r, 0);
                    AddCell(timing, MakeMono(winrt::hstring{ std::to_wstring(packet.Timestamp) }, 11, L"TextFillColorSecondaryBrush"), r, 1);

                    if (asked != 0 && packet.Timestamp >= asked)
                    {
                        AddCell(timing, MakeLabel(winrt::hstring{ std::format(L"{:.2f} ms", static_cast<double>(packet.Timestamp - asked) / ticks) }, 12), r, 2);
                    }
                }

                panel.Children().Append(timing);
            }
        }

        // one broken packet can repeat thousands of times, so only the first few are listed
        constexpr size_t MaximumProblems{ 20 };
        auto const problems = ProblemsFor(row);

        for (size_t i = 0; i < problems.size() && i < MaximumProblems; i++)
        {
            panel.Children().Append(MakeInfoBar(problems[i], controls::InfoBarSeverity::Warning));
        }

        return panel;
    }
}
