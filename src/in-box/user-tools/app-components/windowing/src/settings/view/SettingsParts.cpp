// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Small pieces the Settings window is built from (SettingsParts.h).

#include "pch.h"
#include "SettingsParts.h"

#pragma comment(lib, "dwrite.lib")

namespace settingskit::ui::parts
{
    namespace
    {
        // Sizes and fonts come from the docking library's appearance keys (AppearanceKeys.h), so
        // they follow the app's font and density choices; colors from WinUI's theme resources, so
        // they follow the theme and high contrast.
        constexpr wchar_t StylesXaml[] = LR"xaml(
<ResourceDictionary
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
    <Style x:Key="SettingsViewText" TargetType="TextBlock">
        <Setter Property="FontFamily" Value="{ThemeResource AppPaneTextFontFamily}" />
        <Setter Property="FontSize" Value="{ThemeResource AppPaneTextFontSize}" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>
    <Style x:Key="SettingsViewSubtle" TargetType="TextBlock">
        <Setter Property="FontFamily" Value="{ThemeResource AppStatusBarFontFamily}" />
        <Setter Property="FontSize" Value="{ThemeResource AppStatusBarFontSize}" />
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>
    <Style x:Key="SettingsViewHeading" TargetType="TextBlock">
        <Setter Property="FontFamily" Value="{ThemeResource AppPaneTextFontFamily}" />
        <Setter Property="FontSize" Value="{ThemeResource AppPaneTextFontSize}" />
        <Setter Property="FontWeight" Value="SemiBold" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>
    <Style x:Key="SettingsViewCard" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource ControlFillColorSecondaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource ControlStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="1" />
        <Setter Property="CornerRadius" Value="4" />
        <Setter Property="Padding" Value="{ThemeResource AppRowPadding}" />
    </Style>
    <Style x:Key="SettingsViewBarButton" TargetType="Button" BasedOn="{StaticResource DefaultButtonStyle}">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderThickness" Value="0" />
        <Setter Property="Padding" Value="5,3,5,3" />
        <Setter Property="MinWidth" Value="{ThemeResource AppToolbarButtonSize}" />
        <Setter Property="MinHeight" Value="{ThemeResource AppToolbarButtonSize}" />
        <Setter Property="VerticalAlignment" Value="Center" />
    </Style>
</ResourceDictionary>)xaml";

        wchar_t const* StyleKey(_In_ StylePart part) noexcept
        {
            switch (part)
            {
            case StylePart::Subtle:
                return L"SettingsViewSubtle";
            case StylePart::Heading:
                return L"SettingsViewHeading";
            case StylePart::Card:
                return L"SettingsViewCard";
            case StylePart::BarButton:
                return L"SettingsViewBarButton";
            case StylePart::Text:
            default:
                return L"SettingsViewText";
            }
        }
    }

    _Use_decl_annotations_
    xaml::Style BuiltInStyle(StylePart part)
    {
        static xaml::ResourceDictionary dictionary{ nullptr };

        if (!dictionary)
        {
            dictionary = xaml::Markup::XamlReader::Load(StylesXaml).as<xaml::ResourceDictionary>();
            xaml::Application::Current().Resources().MergedDictionaries().Append(dictionary);
        }

        return dictionary.Lookup(winrt::box_value(StyleKey(part))).as<xaml::Style>();
    }

    _Use_decl_annotations_
    media::Brush ThemeBrush(wchar_t const* key)
    {
        return xaml::Application::Current().Resources().Lookup(winrt::box_value(key)).as<media::Brush>();
    }

    media::Brush Clear()
    {
        return media::SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent());
    }

    winrt::Windows::UI::Color Accent()
    {
        return winrt::unbox_value<winrt::Windows::UI::Color>(xaml::Application::Current().Resources().Lookup(winrt::box_value(L"SystemAccentColor")));
    }

    media::Brush AccentSoft()
    {
        auto accent = Accent();
        accent.A = 0x40;
        return media::SolidColorBrush(accent);
    }

    _Use_decl_annotations_
    controls::FontIcon Icon(wchar_t const* glyph, double size)
    {
        controls::FontIcon icon;
        icon.Glyph(glyph);
        icon.FontFamily(media::FontFamily(L"Segoe Fluent Icons, Segoe MDL2 Assets"));
        icon.FontSize(size);
        icon.VerticalAlignment(xaml::VerticalAlignment::Center);
        return icon;
    }

    _Use_decl_annotations_
    std::wstring AutomationId(std::wstring_view head, std::initializer_list<std::wstring_view> items)
    {
        std::wstring id(head);

        for (auto item : items)
        {
            id += L':';
            id += item;
        }

        return id;
    }

    _Use_decl_annotations_
    std::wstring CommandAutomationId(std::wstring_view command, std::wstring_view pane, std::initializer_list<std::wstring_view> items)
    {
        std::wstring head(command);
        head += L'@';
        head += pane;
        return AutomationId(head, items);
    }

    _Use_decl_annotations_
    void SetAutomationId(xaml::DependencyObject const& element, std::wstring const& id)
    {
        automation::AutomationProperties::SetAutomationId(element, id);
    }

    _Use_decl_annotations_
    controls::Button IconButton(wchar_t const* glyph, std::wstring const& name, xaml::Style const& style, std::function<void()> click)
    {
        controls::Button button;
        button.Style(style);
        button.Content(Icon(glyph, 14));
        automation::AutomationProperties::SetName(button, name);
        controls::ToolTipService::SetToolTip(button, winrt::box_value(name));

        if (click)
        {
            button.Click([click](auto&&, auto&&) { click(); });
        }

        return button;
    }

    _Use_decl_annotations_
    controls::Grid Pill(std::wstring const& text)
    {
        auto accent = ThemeBrush(L"AccentTextFillColorPrimaryBrush");
        controls::Grid pill;
        pill.Height(20);
        pill.VerticalAlignment(xaml::VerticalAlignment::Center);
        pill.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        pill.UseLayoutRounding(true);

        xshapes::Rectangle edge;
        edge.RadiusX(9.5);
        edge.RadiusY(9.5);
        edge.StrokeThickness(1);
        edge.Stroke(accent);
        edge.UseLayoutRounding(false);
        pill.Children().Append(edge);

        controls::TextBlock word;
        word.Text(text);
        word.FontSize(11);
        word.Foreground(accent);
        word.TextLineBounds(xaml::TextLineBounds::Tight);
        word.VerticalAlignment(xaml::VerticalAlignment::Center);
        word.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        word.Margin(xaml::ThicknessHelper::FromLengths(8, 0, 8, 0));
        pill.Children().Append(word);
        automation::AutomationProperties::SetName(pill, text);
        return pill;
    }

    _Use_decl_annotations_
    void SetMarked(controls::TextBlock const& block, std::wstring const& value, size_t start, size_t length)
    {
        block.Inlines().Clear();

        if (start >= value.size() || length == 0)
        {
            block.Text(value);
            return;
        }

        documents::Run before;
        before.Text(value.substr(0, start));
        documents::Run mark;
        mark.Text(value.substr(start, length));
        mark.FontWeight(winrt::Microsoft::UI::Text::FontWeights::Bold());
        mark.TextDecorations(winrt::Windows::UI::Text::TextDecorations::Underline);
        documents::Run after;
        after.Text(value.substr(std::min(value.size(), start + length)));
        block.Inlines().Append(before);
        block.Inlines().Append(mark);
        block.Inlines().Append(after);
    }

    _Use_decl_annotations_
    void Place(xaml::FrameworkElement const& element, int row, int column, int columnSpan)
    {
        if (element)
        {
            controls::Grid::SetRow(element, row);
            controls::Grid::SetColumn(element, column);
            controls::Grid::SetColumnSpan(element, columnSpan);
        }
    }

    _Use_decl_annotations_
    std::wstring Browse(HWND owner, bool folder)
    {
        auto dialog = wil::CoCreateInstanceNoThrow<IFileOpenDialog>(CLSID_FileOpenDialog);

        if (!dialog)
        {
            return {};
        }

        if (folder)
        {
            FILEOPENDIALOGOPTIONS options{};
            LOG_IF_FAILED(dialog->GetOptions(&options));
            LOG_IF_FAILED(dialog->SetOptions(options | FOS_PICKFOLDERS));
        }

        // Failure here is usually Cancel.
        if (FAILED(dialog->Show(owner)))
        {
            return {};
        }

        wil::com_ptr_nothrow<IShellItem> item;
        wil::unique_cotaskmem_string path;

        if (FAILED(LOG_IF_FAILED(dialog->GetResult(&item))) || FAILED(LOG_IF_FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))))
        {
            return {};
        }

        return path.get();
    }

    _Use_decl_annotations_
    bool UsesSlider(Setting const& setting) noexcept
    {
        if (setting.kind == Kind::Choice)
        {
            return setting.slider && setting.choices.size() >= 2;
        }

        return setting.kind == Kind::Number && setting.zeroLabel.empty() && setting.step >= 1 && (setting.max - setting.min) / setting.step <= 200;
    }
}

namespace settingskit::ui
{
    std::vector<std::wstring> const& InstalledFonts()
    {
        static std::vector<std::wstring> families = []
        {
            std::vector<std::wstring> out;
            wil::com_ptr_nothrow<IDWriteFactory> factory;

            if (FAILED(LOG_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.put())))))
            {
                return out;
            }

            wil::com_ptr_nothrow<IDWriteFontCollection> collection;

            if (FAILED(LOG_IF_FAILED(factory->GetSystemFontCollection(&collection, FALSE))))
            {
                return out;
            }

            for (UINT32 i = 0; i < collection->GetFontFamilyCount(); i++)
            {
                wil::com_ptr_nothrow<IDWriteFontFamily> family;
                wil::com_ptr_nothrow<IDWriteLocalizedStrings> names;

                if (FAILED(collection->GetFontFamily(i, &family)) || FAILED(family->GetFamilyNames(&names)))
                {
                    continue;
                }

                UINT32 index = 0;
                BOOL exists = FALSE;

                if (FAILED(names->FindLocaleName(L"en-us", &index, &exists)) || !exists)
                {
                    index = 0;
                }

                UINT32 length = 0;

                if (FAILED(names->GetStringLength(index, &length)))
                {
                    continue;
                }

                std::wstring name(length + 1, L'\0');

                if (SUCCEEDED(names->GetString(index, name.data(), length + 1)))
                {
                    name.resize(length);
                    out.push_back(std::move(name));
                }
            }

            std::sort(out.begin(), out.end(), [](std::wstring const& a, std::wstring const& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
            return out;
        }();

        return families;
    }
}
