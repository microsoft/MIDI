// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiPageParts.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midiexplorer::resources;

namespace midiexplorer
{
    _Use_decl_annotations_
    std::wstring LoadResourceText(uint16_t resourceId) noexcept
    {
        try
        {
            auto const instance = ::GetModuleHandleW(nullptr);
            auto const found = ::FindResourceW(instance, MAKEINTRESOURCEW(resourceId), RT_RCDATA);

            if (found == nullptr)
            {
                return {};
            }

            auto const size = ::SizeofResource(instance, found);
            auto const loaded = ::LoadResource(instance, found);
            auto const data = loaded == nullptr ? nullptr : static_cast<char const*>(::LockResource(loaded));

            if (data == nullptr || size == 0)
            {
                return {};
            }

            return Utf8ToWide(std::string_view{ data, size });
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to read built-in data.")

        return {};
    }

    _Use_decl_annotations_
    std::wstring Utf8ToWide(std::string_view text)
    {
        if (text.size() >= 3 && static_cast<uint8_t>(text[0]) == 0xEF && static_cast<uint8_t>(text[1]) == 0xBB && static_cast<uint8_t>(text[2]) == 0xBF)
        {
            text.remove_prefix(3);
        }

        if (text.empty())
        {
            return {};
        }

        auto const count = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);

        if (count <= 0)
        {
            return {};
        }

        std::wstring wide(static_cast<size_t>(count), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), count);
        return wide;
    }

    _Use_decl_annotations_
    std::wstring TryGetString(std::wstring_view key) noexcept
    {
        try
        {
            auto const text = res::GetString(key);

            // the loader gives back the key itself when it has nothing
            if (text.empty() || std::wstring_view{ text } == key)
            {
                return {};
            }

            return std::wstring{ text };
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    std::string WideToUtf8(std::wstring_view text)
    {
        if (text.empty())
        {
            return {};
        }

        auto const count = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);

        if (count <= 0)
        {
            return {};
        }

        std::string narrow(static_cast<size_t>(count), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), narrow.data(), count, nullptr, nullptr);
        return narrow;
    }

    _Use_decl_annotations_
    bool ParseHex(std::wstring_view text, std::vector<uint8_t>& bytes)
    {
        bytes.clear();
        std::wstring token{};

        auto flush = [&]() -> bool
        {
            if (token.empty())
            {
                return true;
            }

            if (token.size() > 2 && token[0] == L'0' && (token[1] == L'x' || token[1] == L'X'))
            {
                token.erase(0, 2);
            }

            if (token.empty() || token.size() > 2 || token.find_first_not_of(L"0123456789abcdefABCDEF") != std::wstring::npos)
            {
                return false;
            }

            bytes.push_back(static_cast<uint8_t>(std::stoul(token, nullptr, 16)));
            token.clear();
            return true;
        };

        for (auto const c : text)
        {
            if (c == L' ' || c == L',' || c == L'\t' || c == L'\r' || c == L'\n')
            {
                if (!flush()) return false;
            }
            else
            {
                token.push_back(c);
            }
        }

        return flush();
    }

    _Use_decl_annotations_
    std::wstring ReadUtf8File(std::filesystem::path const& path, size_t maximumBytes) noexcept
    {
        try
        {
            wil::unique_hfile file{ ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) };

            if (!file)
            {
                return {};
            }

            LARGE_INTEGER size{};

            if (!::GetFileSizeEx(file.get(), &size) || static_cast<uint64_t>(size.QuadPart) > maximumBytes)
            {
                return {};
            }

            std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
            DWORD read{ 0 };

            if (!bytes.empty() && !::ReadFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr))
            {
                return {};
            }

            bytes.resize(read);
            return Utf8ToWide(bytes);
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to read a file.")

        return {};
    }

    _Use_decl_annotations_
    bool WriteUtf8File(std::filesystem::path const& path, std::wstring_view text) noexcept
    {
        try
        {
            std::error_code ec{};
            std::filesystem::create_directories(path.parent_path(), ec);

            // written beside the file and swapped in, so a failure never leaves half a file
            auto const temporary = std::filesystem::path{ path }.concat(L".new");
            auto const bytes = WideToUtf8(text);

            {
                wil::unique_hfile file{ ::CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };

                if (!file)
                {
                    return false;
                }

                DWORD written{ 0 };

                if (!::WriteFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) || written != bytes.size())
                {
                    return false;
                }
            }

            return ::MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to write a file.")

        return false;
    }

    namespace
    {
        std::filesystem::path KnownFolder(KNOWNFOLDERID const& id) noexcept
        {
            try
            {
                wil::unique_cotaskmem_string folder{};

                if (SUCCEEDED(::SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, folder.put())))
                {
                    return std::filesystem::path{ folder.get() };
                }
            }
            catch (...)
            {
            }

            return {};
        }
    }

    std::filesystem::path RefreshedSysExIdPath() noexcept
    {
        auto const folder = KnownFolder(FOLDERID_LocalAppData);
        return folder.empty() ? folder : folder / L"Microsoft" / L"MIDI" / L"Explorer" / L"MidiSysExIds.json";
    }

    std::filesystem::path ExtraCatalogFolder() noexcept
    {
        try
        {
            auto const folder = KnownFolder(FOLDERID_Documents);
            return folder.empty() ? folder : folder / std::wstring{ res::GetString(L"CiCatalogFolderName") };
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    controls::TextBlock MakeLabel(winrt::hstring const& text, double fontSize, wchar_t const* brushKey)
    {
        controls::TextBlock block{};
        block.Text(text);
        block.FontSize(fontSize);
        block.TextWrapping(xaml::TextWrapping::Wrap);
        block.VerticalAlignment(xaml::VerticalAlignment::Center);

        if (brushKey != nullptr)
        {
            block.Foreground(::midiapp::ThemeBrushes::Current().Get(brushKey));
        }

        return block;
    }

    _Use_decl_annotations_
    controls::TextBlock MakeMono(winrt::hstring const& text, double fontSize, wchar_t const* brushKey)
    {
        auto block = MakeLabel(text, fontSize, brushKey);
        block.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas, Courier New" });
        block.IsTextSelectionEnabled(true);
        return block;
    }

    _Use_decl_annotations_
    controls::Grid MakeChip(winrt::hstring const& text, wchar_t const* brushKey, bool square)
    {
        // A plain pill has no border, which reads more easily. A status (OK, NAK, Waiting) keeps an
        // outline in its color, so it stands out from the plain ones.
        bool const status = brushKey != nullptr && std::wstring_view{ brushKey }.starts_with(L"SystemFillColor");
        double const height = square ? 18.0 : 22.0;

        controls::Grid chip{};
        chip.Height(height);
        chip.VerticalAlignment(xaml::VerticalAlignment::Center);

        xaml::Shapes::Rectangle shape{};
        shape.RadiusX(square ? 3.0 : height / 2.0);
        shape.RadiusY(square ? 3.0 : height / 2.0);
        shape.UseLayoutRounding(false);
        shape.Fill(::midiapp::ThemeBrushes::Current().Get(L"SubtleFillColorSecondaryBrush"));

        if (status)
        {
            shape.StrokeThickness(1);
            shape.Stroke(::midiapp::ThemeBrushes::Current().Get(brushKey));
        }

        chip.Children().Append(shape);

        auto label = MakeLabel(text, square ? 10 : 11, brushKey != nullptr ? brushKey : L"TextFillColorSecondaryBrush");
        label.TextWrapping(xaml::TextWrapping::NoWrap);
        label.VerticalAlignment(xaml::VerticalAlignment::Center);
        label.Margin(square ? xaml::ThicknessHelper::FromLengths(6, 0, 6, 1) : xaml::ThicknessHelper::FromLengths(9, 0, 9, 1));
        chip.Children().Append(label);
        return chip;
    }

    _Use_decl_annotations_
    controls::TextBlock ChipLabel(controls::Grid const& chip) noexcept
    {
        try
        {
            if (chip != nullptr && chip.Children().Size() > 1)
            {
                return chip.Children().GetAt(1).try_as<controls::TextBlock>();
            }
        }
        catch (...)
        {
        }

        return nullptr;
    }

    _Use_decl_annotations_
    controls::ListViewItem MakeRequestSectionHeader(winrt::hstring const& text, bool offered, bool expanded, int32_t section)
    {
        controls::Grid row{};
        row.ColumnSpacing(8);
        controls::ColumnDefinition chevronColumn{};
        chevronColumn.Width(xaml::GridLengthHelper::Auto());
        row.ColumnDefinitions().Append(chevronColumn);
        row.ColumnDefinitions().Append(controls::ColumnDefinition{});
        controls::ColumnDefinition noteColumn{};
        noteColumn.Width(xaml::GridLengthHelper::Auto());
        row.ColumnDefinitions().Append(noteColumn);

        controls::FontIcon chevron{};
        chevron.Glyph(expanded ? L"\uE70D" : L"\uE76C");
        chevron.FontSize(10);
        chevron.Foreground(::midiapp::ThemeBrushes::Current().Get(L"TextFillColorSecondaryBrush"));
        row.Children().Append(chevron);

        auto title = MakeLabel(text, 13, offered ? nullptr : L"TextFillColorTertiaryBrush");
        title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        controls::Grid::SetColumn(title, 1);
        row.Children().Append(title);

        if (!offered)
        {
            auto note = MakeMono(res::GetString(L"CiNotOffered"), 11, L"TextFillColorTertiaryBrush");
            controls::Grid::SetColumn(note, 2);
            row.Children().Append(note);
        }

        controls::ListViewItem item{};
        item.Tag(winrt::box_value(winrt::hstring{ L"section:" + std::to_wstring(section) }));
        item.Content(row);
        item.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
        item.MinHeight(30);
        item.Padding(xaml::ThicknessHelper::FromLengths(8, 0, 8, 0));
        xaml::Automation::AutomationProperties::SetName(item, offered ? text : res::FormatString(L"CiCategoryNotOfferedFormat", text));
        xaml::Automation::AutomationProperties::SetHelpText(item, res::GetString(expanded ? L"CiSectionExpanded" : L"CiSectionCollapsed"));
        return item;
    }

    _Use_decl_annotations_
    std::wstring UpperCase(std::wstring const& text)
    {
        std::wstring upper(text.size() + 8, L'\0');
        auto const length = ::LCMapStringEx(LOCALE_NAME_USER_DEFAULT, LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING, text.c_str(), static_cast<int>(text.size()),
            upper.data(), static_cast<int>(upper.size()), nullptr, nullptr, 0);
        upper.resize(length > 0 ? static_cast<size_t>(length) : 0);
        return length > 0 ? upper : text;
    }

    _Use_decl_annotations_
    controls::Button MakeSmallButton(winrt::hstring const& text, wchar_t const* glyph)
    {
        controls::StackPanel content{};
        content.Orientation(controls::Orientation::Horizontal);
        content.Spacing(6);

        controls::FontIcon icon{};
        icon.Glyph(glyph);
        icon.FontSize(12);
        content.Children().Append(icon);
        content.Children().Append(MakeLabel(text, 12));

        controls::Button button{};
        button.Content(content);
        button.Padding(xaml::ThicknessHelper::FromLengths(8, 3, 8, 4));
        xaml::Automation::AutomationProperties::SetName(button, text);
        return button;
    }

    _Use_decl_annotations_
    wchar_t const* KindBrushKey(::midiapp::ci::FieldKind kind) noexcept
    {
        switch (kind)
        {
        case ::midiapp::ci::FieldKind::Frame: return L"CiKindFrameBrush";
        case ::midiapp::ci::FieldKind::Address: return L"CiKindAddressBrush";
        case ::midiapp::ci::FieldKind::Muid: return L"CiKindMuidBrush";
        case ::midiapp::ci::FieldKind::Identity: return L"CiKindIdentityBrush";
        case ::midiapp::ci::FieldKind::Json: return L"CiKindJsonBrush";
        case ::midiapp::ci::FieldKind::Body: return L"CiKindBodyBrush";
        default: return L"CiKindValueBrush";
        }
    }

    _Use_decl_annotations_
    void CopyText(std::wstring const& text) noexcept
    {
        try
        {
            winrt::Windows::ApplicationModel::DataTransfer::DataPackage package{};
            package.SetText(text);
            winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to copy to the clipboard.")
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MakeSegmented(winrt::hstring const& name, std::vector<winrt::hstring> const& labels, size_t selected, std::function<void(size_t)> const& choose)
    {
        controls::StackPanel strip{};
        strip.Orientation(controls::Orientation::Horizontal);
        strip.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        xaml::Automation::AutomationProperties::SetName(strip, name);

        for (size_t i = 0; i < labels.size(); ++i)
        {
            bool const first = i == 0;
            bool const last = i + 1 == labels.size();

            controls::Primitives::ToggleButton segment{};
            segment.Content(winrt::box_value(labels[i]));
            segment.IsChecked(i == selected);
            segment.Height(26);
            segment.MinHeight(0);
            segment.FontSize(12);
            segment.Padding(xaml::ThicknessHelper::FromLengths(10, 0, 10, 0));
            segment.VerticalAlignment(xaml::VerticalAlignment::Center);

            // only the outside ends are rounded; neighbors overlap by one pixel so their borders join
            segment.CornerRadius(xaml::CornerRadiusHelper::FromRadii(first ? 4 : 0, last ? 4 : 0, last ? 4 : 0, first ? 4 : 0));

            if (!first)
            {
                segment.Margin(xaml::ThicknessHelper::FromLengths(-1, 0, 0, 0));
            }

            xaml::Automation::AutomationProperties::SetName(segment, labels[i]);
            xaml::Automation::AutomationProperties::SetHelpText(segment, name);
            xaml::Automation::AutomationProperties::SetPositionInSet(segment, static_cast<int32_t>(i) + 1);
            xaml::Automation::AutomationProperties::SetSizeOfSet(segment, static_cast<int32_t>(labels.size()));

            // the sender and its parent, not captures, so nothing holds itself alive
            segment.Click([choose, i](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    auto const clicked = sender.as<controls::Primitives::ToggleButton>();

                    // the button has already flipped itself: on means it was just chosen, off means
                    // the chosen one was clicked again, and a segment stays chosen
                    bool const changed = winrt::unbox_value_or<bool>(clicked.IsChecked(), false);

                    if (auto const panel = clicked.Parent().try_as<controls::Panel>())
                    {
                        uint32_t index{ 0 };

                        for (auto const& child : panel.Children())
                        {
                            if (auto const other = child.try_as<controls::Primitives::ToggleButton>())
                            {
                                other.IsChecked(index == i);
                            }

                            ++index;
                        }
                    }

                    clicked.IsChecked(true);

                    if (changed)
                    {
                        choose(i);
                    }
                }
                MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to choose a segment.")
            });

            strip.Children().Append(segment);
        }

        return strip;
    }

    _Use_decl_annotations_
    std::wstring GroupedNumber(uint64_t number) noexcept
    {
        try
        {
            auto digits = std::to_wstring(number);
            wchar_t separator[8]{};

            if (::GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_STHOUSAND, separator, ARRAYSIZE(separator)) > 0)
            {
                for (auto i = static_cast<int64_t>(digits.size()) - 3; i > 0; i -= 3)
                {
                    digits.insert(static_cast<size_t>(i), separator);
                }
            }

            return digits;
        }
        catch (...)
        {
            return {};
        }
    }

    _Use_decl_annotations_
    std::wstring JsonString(json::JsonObject const& object, std::wstring_view key) noexcept
    {
        try
        {
            if (object != nullptr)
            {
                if (auto const value = object.TryLookup(key); value != nullptr && value.ValueType() == json::JsonValueType::String)
                {
                    return std::wstring{ value.GetString() };
                }
            }
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    double JsonNumber(json::JsonObject const& object, std::wstring_view key, double fallback) noexcept
    {
        try
        {
            if (object != nullptr)
            {
                if (auto const value = object.TryLookup(key); value != nullptr && value.ValueType() == json::JsonValueType::Number)
                {
                    return value.GetNumber();
                }
            }
        }
        catch (...)
        {
        }

        return fallback;
    }

    _Use_decl_annotations_
    json::JsonArray JsonArrayOrNull(json::JsonObject const& object, std::wstring_view key) noexcept
    {
        try
        {
            if (object != nullptr)
            {
                if (auto const value = object.TryLookup(key); value != nullptr && value.ValueType() == json::JsonValueType::Array)
                {
                    return value.GetArray();
                }
            }
        }
        catch (...)
        {
        }

        return nullptr;
    }
}
