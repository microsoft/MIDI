// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// UMP fields: every Universal MIDI Packet message, grouped by message type, with its words drawn
// as colored bit fields the way Decode UMP words draws one message. The messages and their
// fields are in UmpFieldCatalog.h.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"
#include "UmpFieldCatalog.h"

namespace res = ::midimultitool::resources;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        using ::midicalc::UmpField;
        using ::midicalc::UmpFieldRole;
        using ::midicalc::UmpMessageLayout;

        constexpr double NameColumnWidth = 220.0;
        constexpr double WordColumnWidth = 60.0;
        constexpr double CellHeight = 40.0;
        constexpr int32_t BitsPerWord = 32;

        media::Brush ThemeBrush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        // The comps' colors, the same as Decode UMP words: alike on light and dark backgrounds,
        // with black text on them. Reserved bits take the theme's own quiet fill instead.
        winrt::Windows::UI::Color RoleColor(_In_ UmpFieldRole role) noexcept
        {
            switch (role)
            {
            case UmpFieldRole::Header:  return { 0xFF, 0xB8, 0xB8, 0xB8 };
            case UmpFieldRole::Address: return { 0xFF, 0x4C, 0xC2, 0xFF };
            case UmpFieldRole::Value:   return { 0xFF, 0xF7, 0xA7, 0x5C };
            case UmpFieldRole::Option:  return { 0xFF, 0xA7, 0x8B, 0xFA };
            default:                    return { 0x00, 0x00, 0x00, 0x00 };
            }
        }

        wchar_t const* RoleKey(_In_ UmpFieldRole role) noexcept
        {
            switch (role)
            {
            case UmpFieldRole::Header:  return L"UmpFieldsRoleHeader";
            case UmpFieldRole::Address: return L"UmpFieldsRoleAddress";
            case UmpFieldRole::Value:   return L"UmpFieldsRoleValue";
            case UmpFieldRole::Option:  return L"UmpFieldsRoleOption";
            case UmpFieldRole::Unused:  return L"UmpFieldsRoleUnused";
            default:                    return L"UmpFieldsRoleReserved";
            }
        }

        // Reserved and unused bits carry nothing, so they're drawn quietly.
        bool IsQuiet(_In_ UmpFieldRole role) noexcept
        {
            return role == UmpFieldRole::Reserved || role == UmpFieldRole::Unused;
        }

        // A field's name, with its number filled in for one of a numbered set.
        winrt::hstring FieldName(_In_ UmpField const& field)
        {
            auto const key = std::wstring{ L"UmpField" } + std::wstring{ field.Key };
            return field.Number > 0 ? res::FormatString(key, field.Number) : res::GetString(key);
        }

        std::wstring Hex(_In_ uint32_t value, _In_ uint8_t bits)
        {
            auto const digits = (std::max)(1, (bits + 3) / 4);
            return std::format(L"0x{:0{}X}", value, digits);
        }

        // The field set into the bits of a message: a background, and the bits on the row grid.
        void SetRoleLook(_In_ controls::Border const& cell, _In_ UmpFieldRole role)
        {
            if (IsQuiet(role))
            {
                cell.Background(ThemeBrush(L"SubtleFillColorSecondaryBrush"));
                cell.BorderBrush(ThemeBrush(L"ControlStrokeColorDefaultBrush"));
                cell.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
            }
            else
            {
                cell.Background(media::SolidColorBrush{ RoleColor(role) });
            }
        }

        media::Brush RoleText(_In_ UmpFieldRole role, _In_ bool primary)
        {
            if (IsQuiet(role))
            {
                return ThemeBrush(L"TextFillColorTertiaryBrush");
            }

            return media::SolidColorBrush{ winrt::Windows::UI::Color{ static_cast<uint8_t>(primary ? 0xE6 : 0xB0), 0, 0, 0 } };
        }

        // Columns for the name, the word label, then one per bit.
        controls::Grid MakeMessageGrid()
        {
            controls::Grid grid{};

            controls::ColumnDefinition name{};
            name.Width(xaml::GridLengthHelper::FromPixels(NameColumnWidth));
            grid.ColumnDefinitions().Append(name);

            controls::ColumnDefinition word{};
            word.Width(xaml::GridLengthHelper::FromPixels(WordColumnWidth));
            grid.ColumnDefinitions().Append(word);

            for (int32_t bit = 0; bit < BitsPerWord; bit++)
            {
                controls::ColumnDefinition column{};
                column.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                grid.ColumnDefinitions().Append(column);
            }

            return grid;
        }

        // Bit numbers over the bits, 31 on the left.
        controls::Grid MakeBitRuler()
        {
            auto ruler = MakeMessageGrid();
            ruler.Margin(xaml::ThicknessHelper::FromLengths(13, 8, 13, 2));
            xaml::Automation::AutomationProperties::SetAccessibilityView(ruler, xaml::Automation::Peers::AccessibilityView::Raw);

            for (int32_t bit = BitsPerWord - 1; bit >= 0; bit--)
            {
                controls::TextBlock number{};
                number.Text(winrt::to_hstring(bit));
                number.FontSize(9);
                number.TextAlignment(xaml::TextAlignment::Center);
                number.Foreground(ThemeBrush(bit % 8 == 0 || bit == BitsPerWord - 1 ? L"TextFillColorSecondaryBrush" : L"TextFillColorTertiaryBrush"));

                controls::Grid::SetColumn(number, 2 + (BitsPerWord - 1 - bit));
                ruler.Children().Append(number);
            }

            return ruler;
        }

        // "Message type 0x4, status 0x9" and the like, from the fields that never change.
        winrt::hstring IdentityText(_In_ UmpMessageLayout const& layout)
        {
            std::optional<std::wstring> bank{};
            std::optional<std::wstring> status{};

            for (auto const& field : layout.Fields)
            {
                if (!field.Fixed.has_value())
                {
                    continue;
                }

                if (field.Key == L"StatusBank")
                {
                    bank = Hex(field.Fixed.value(), field.Bits);
                }
                else if (field.Key == L"Status" || field.Key == L"Opcode")
                {
                    status = Hex(field.Fixed.value(), field.Bits);
                }
            }

            auto const type = Hex(layout.MessageType, 4);

            if (bank.has_value() && status.has_value())
            {
                return res::FormatString(L"UmpFieldsIdBankStatusFormat", type, bank.value(), status.value());
            }

            if (bank.has_value())
            {
                return res::FormatString(L"UmpFieldsIdBankFormat", type, bank.value());
            }

            if (status.has_value())
            {
                return res::FormatString(L"UmpFieldsIdStatusFormat", type, status.value());
            }

            return res::FormatString(L"UmpFieldsIdTypeFormat", type);
        }

        controls::TextBlock Caption(_In_ winrt::hstring const& text, _In_ wchar_t const* brushKey)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(12);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Foreground(ThemeBrush(brushKey));
            return block;
        }

        // One run of a field inside one word. A field that crosses into the next word is drawn
        // as a run in each.
        void AddCell(
            _In_ controls::Grid const& grid,
            _In_ UmpField const& field,
            _In_ winrt::hstring const& name,
            _In_ int32_t word,
            _In_ int32_t highBit,
            _In_ int32_t lowBit)
        {
            auto const bits = highBit - lowBit + 1;

            controls::Border cell{};
            cell.Height(CellHeight);
            cell.Margin(xaml::ThicknessHelper::FromUniformLength(1));
            cell.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(3));
            SetRoleLook(cell, field.Role);

            // where it is, and what it is for
            std::wstring tip{ name };
            tip += L"\n";
            tip += bits == 1
                ? std::wstring{ res::FormatString(L"UmpFieldsTipBitFormat", word + 1, highBit) }
                : std::wstring{ res::FormatString(L"UmpFieldsTipBitsFormat", word + 1, highBit, lowBit) };

            if (field.Bits != bits)
            {
                tip += L"\n";
                tip += res::FormatString(L"UmpFieldsTipSizeFormat", static_cast<int32_t>(field.Bits));
            }

            if (field.Fixed.has_value())
            {
                tip += L"\n";
                tip += res::FormatString(L"UmpFieldsTipFixedFormat", Hex(field.Fixed.value(), field.Bits));
            }

            tip += L"\n";
            tip += res::GetString(RoleKey(field.Role));

            controls::ToolTipService::SetToolTip(cell, winrt::box_value(winrt::hstring{ tip }));

            // a reserved bit on its own says nothing worth the room
            if (!(IsQuiet(field.Role) && bits == 1))
            {
                controls::StackPanel text{};
                text.VerticalAlignment(xaml::VerticalAlignment::Center);
                text.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                text.Padding(xaml::ThicknessHelper::FromLengths(2, 0, 2, 0));

                auto const shortName = bits <= 4 && !field.Abbreviation.empty();

                controls::TextBlock label{};
                label.Text(shortName ? winrt::hstring{ field.Abbreviation } : name);
                label.FontSize(11);
                label.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                label.TextAlignment(xaml::TextAlignment::Center);
                label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                label.Foreground(RoleText(field.Role, true));

                // a screen reader hears the whole tip, not the short name
                std::wstring spoken{ tip };
                std::replace(spoken.begin(), spoken.end(), L'\n', L' ');
                xaml::Automation::AutomationProperties::SetName(label, winrt::hstring{ spoken });

                controls::TextBlock detail{};
                detail.FontSize(10);
                detail.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                detail.TextAlignment(xaml::TextAlignment::Center);
                detail.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                detail.Foreground(RoleText(field.Role, false));
                xaml::Automation::AutomationProperties::SetAccessibilityView(detail, xaml::Automation::Peers::AccessibilityView::Raw);

                if (field.Fixed.has_value())
                {
                    detail.Text(winrt::hstring{ Hex(field.Fixed.value(), field.Bits) });
                }
                else if (bits == 1)
                {
                    detail.Text(winrt::to_hstring(highBit));
                }
                else
                {
                    detail.Text(winrt::hstring{ std::format(L"{}\u2013{}", highBit, lowBit) });
                }

                text.Children().Append(label);
                text.Children().Append(detail);
                cell.Child(text);
            }

            controls::Grid::SetRow(cell, word);
            controls::Grid::SetColumn(cell, 2 + (BitsPerWord - 1 - highBit));
            controls::Grid::SetColumnSpan(cell, bits);
            grid.Children().Append(cell);
        }

        xaml::FrameworkElement MakeMessageCard(_In_ UmpMessageLayout const& layout)
        {
            controls::Border card{};
            card.Background(ThemeBrush(L"CardBackgroundFillColorDefaultBrush"));
            card.BorderBrush(ThemeBrush(L"CardStrokeColorDefaultBrush"));
            card.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
            card.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(8));
            card.Padding(xaml::ThicknessHelper::FromUniformLength(12));
            card.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 8));

            auto grid = MakeMessageGrid();
            grid.RowSpacing(2);

            for (int32_t word = 0; word < layout.Words; word++)
            {
                controls::RowDefinition row{};
                row.Height(xaml::GridLengthHelper::Auto());
                grid.RowDefinitions().Append(row);

                auto label = Caption(res::FormatString(L"UmpFieldsWordFormat", word + 1), L"TextFillColorSecondaryBrush");
                label.VerticalAlignment(xaml::VerticalAlignment::Center);
                label.TextWrapping(xaml::TextWrapping::NoWrap);
                controls::Grid::SetRow(label, word);
                controls::Grid::SetColumn(label, 1);
                grid.Children().Append(label);
            }

            // ---- the name, how to tell it apart, and the messages that share its layout
            controls::StackPanel about{};
            about.Spacing(2);
            about.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 12, 0));

            controls::TextBlock name{};
            name.Text(res::GetString(std::wstring{ L"UmpMessage" } + std::wstring{ layout.NameKey }));
            name.FontSize(14);
            name.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            name.TextWrapping(xaml::TextWrapping::Wrap);
            name.IsTextSelectionEnabled(true);
            xaml::Automation::AutomationProperties::SetHeadingLevel(name, xaml::Automation::Peers::AutomationHeadingLevel::Level3);
            about.Children().Append(name);

            about.Children().Append(Caption(IdentityText(layout), L"TextFillColorSecondaryBrush"));

            if (!layout.SharedBy.empty())
            {
                about.Children().Append(Caption(res::GetString(L"UmpFieldsSharedBy"), L"TextFillColorSecondaryBrush"));

                for (auto const& shared : layout.SharedBy)
                {
                    auto line = Caption(res::FormatString(L"UmpFieldsSharedByItemFormat",
                        std::wstring{ shared.Status },
                        res::GetString(std::wstring{ L"UmpMessage" } + std::wstring{ shared.NameKey })), L"TextFillColorTertiaryBrush");
                    line.Margin(xaml::ThicknessHelper::FromLengths(8, 0, 0, 0));
                    about.Children().Append(line);
                }
            }

            controls::Grid::SetRowSpan(about, (std::max)(1, static_cast<int32_t>(layout.Words)));
            grid.Children().Append(about);

            // ---- the fields, split where they cross from one word into the next
            int32_t position{ 0 };

            for (auto const& field : layout.Fields)
            {
                auto const fieldName = FieldName(field);
                auto remaining = static_cast<int32_t>(field.Bits);

                while (remaining > 0)
                {
                    auto const word = position / BitsPerWord;
                    auto const highBit = BitsPerWord - 1 - position % BitsPerWord;
                    auto const run = (std::min)(remaining, highBit + 1);

                    if (word >= layout.Words)
                    {
                        break;
                    }

                    AddCell(grid, field, fieldName, word, highBit, highBit - run + 1);

                    position += run;
                    remaining -= run;
                }
            }

            card.Child(grid);
            return card;
        }

        xaml::FrameworkElement MakeLegend()
        {
            controls::StackPanel legend{};
            legend.Orientation(controls::Orientation::Horizontal);
            legend.Spacing(16);
            legend.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 8));

            for (auto const role : { UmpFieldRole::Header, UmpFieldRole::Address, UmpFieldRole::Value, UmpFieldRole::Option, UmpFieldRole::Reserved, UmpFieldRole::Unused })
            {
                controls::StackPanel item{};
                item.Orientation(controls::Orientation::Horizontal);
                item.Spacing(6);

                controls::Border swatch{};
                swatch.Width(16);
                swatch.Height(16);
                swatch.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(3));
                swatch.VerticalAlignment(xaml::VerticalAlignment::Center);
                SetRoleLook(swatch, role);

                auto text = Caption(res::GetString(RoleKey(role)), L"TextFillColorSecondaryBrush");
                text.VerticalAlignment(xaml::VerticalAlignment::Center);
                text.TextWrapping(xaml::TextWrapping::NoWrap);

                item.Children().Append(swatch);
                item.Children().Append(text);
                legend.Children().Append(item);
            }

            controls::ScrollViewer scroller{};
            scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            scroller.HorizontalScrollMode(controls::ScrollMode::Auto);
            scroller.VerticalScrollMode(controls::ScrollMode::Disabled);
            scroller.Content(legend);
            return scroller;
        }

        xaml::FrameworkElement MakeGroupHeader(_In_ uint8_t messageType)
        {
            controls::StackPanel header{};
            header.Margin(xaml::ThicknessHelper::FromLengths(0, 20, 0, 0));

            controls::TextBlock title{};
            title.Text(res::FormatString(L"UmpFieldsGroupTitleFormat", Hex(messageType, 4),
                res::GetString(std::format(L"UmpFieldsGroup{:X}", messageType))));
            title.FontSize(20);
            title.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            title.TextWrapping(xaml::TextWrapping::Wrap);
            xaml::Automation::AutomationProperties::SetHeadingLevel(title, xaml::Automation::Peers::AutomationHeadingLevel::Level2);
            header.Children().Append(title);

            auto const words = ::midicalc::UmpWordsForMessageType(messageType);
            header.Children().Append(Caption(words == 1
                ? res::GetString(L"UmpFieldsGroupSizeOne")
                : res::FormatString(L"UmpFieldsGroupSizeFormat", words * BitsPerWord, static_cast<int32_t>(words)),
                L"TextFillColorSecondaryBrush"));

            header.Children().Append(MakeBitRuler());
            return header;
        }
    }

    void MainWindow::BuildUmpFieldsPage() noexcept
    {
        if (m_umpFieldsBuilt)
        {
            return;
        }

        try
        {
            m_umpFieldsBuilt = true;

            controls::StackPanel table{};
            table.MaxWidth(1600);
            table.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            table.Children().Append(MakeLegend());

            std::optional<uint8_t> group{};

            for (auto const& layout : ::midicalc::UmpMessageLayouts())
            {
                if (!group.has_value() || group.value() != layout.MessageType)
                {
                    group = layout.MessageType;
                    table.Children().Append(MakeGroupHeader(layout.MessageType));
                }

                table.Children().Append(MakeMessageCard(layout));
            }

            auto disclaimer = Caption(res::FormatString(L"UmpFieldsDisclaimerFormat", std::wstring{ ::midicalc::UmpSpecificationVersion }), L"TextFillColorSecondaryBrush");
            disclaimer.Margin(xaml::ThicknessHelper::FromLengths(0, 16, 0, 0));
            disclaimer.IsTextSelectionEnabled(true);
            table.Children().Append(disclaimer);

            UmpFieldsPage().Children().Append(table);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the UMP fields page.")
    }
}
