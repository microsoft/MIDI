// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The library's styles, as XAML loaded once at start. Every brush is a theme resource from WinUI,
// so the windows follow Windows' light, dark, and high contrast settings with no code here.

#include "pch.h"
#include "DockControls.h"

namespace docking::ui
{
    namespace
    {
        constexpr wchar_t ResourcesXaml[] = LR"(
<ResourceDictionary
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">

    <Style x:Key="DockWindowRoot" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseBrush}" />
    </Style>

    <Style x:Key="DockWindowRootClear" TargetType="Grid">
        <Setter Property="Background" Value="Transparent" />
    </Style>

    <Style x:Key="DockBackdropTheme" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseAltBrush}" />
    </Style>

    <Style x:Key="DockBackdropDim" TargetType="Rectangle">
        <Setter Property="Fill" Value="{ThemeResource SolidBackgroundFillColorBaseBrush}" />
    </Style>

    <Style x:Key="DockSplitterDivider" TargetType="Rectangle">
        <Setter Property="Fill" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
    </Style>

    <Style x:Key="DockCaptionButton" TargetType="Button">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderThickness" Value="0" />
        <Setter Property="Padding" Value="0" />
        <Setter Property="MinWidth" Value="0" />
        <Setter Property="MinHeight" Value="0" />
        <Setter Property="CornerRadius" Value="0" />
        <Setter Property="IsTabStop" Value="False" />
        <Setter Property="VerticalAlignment" Value="Stretch" />
        <Setter Property="HorizontalContentAlignment" Value="Center" />
        <Setter Property="VerticalContentAlignment" Value="Center" />
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}" />
    </Style>

    <Style x:Key="DockTitleBarClear" TargetType="Grid">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,0,1" />
    </Style>

    <Style x:Key="DockTitleBar" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseAltBrush}" />
        <Setter Property="BackgroundSizing" Value="OuterBorderEdge" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,0,1" />
    </Style>

    <Style x:Key="DockTitleText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}" />
        <Setter Property="FontSize" Value="12" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <!-- DockOptions::mainTitleNamePlate: a selected tab's fill and divider (DockTabRootSelected). -->
    <Style x:Key="DockTitleNamePlate" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,1,0" />
    </Style>

    <Style x:Key="DockSubtleText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
        <Setter Property="FontSize" Value="12" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <Style x:Key="DockHeader" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorSecondaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,0,1" />
        <Setter Property="BackgroundSizing" Value="OuterBorderEdge" />
    </Style>

    <Style x:Key="DockHeaderFocused" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorTertiaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,0,1" />
        <Setter Property="BackgroundSizing" Value="OuterBorderEdge" />
    </Style>

    <Style x:Key="DockBody" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseBrush}" />
    </Style>

    <Style x:Key="DockBodyClear" TargetType="Border" BasedOn="{StaticResource DockBody}">
        <Setter Property="Background" Value="Transparent" />
    </Style>

    <Style x:Key="DockTabRoot" TargetType="Grid">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,1,0" />
    </Style>

    <Style x:Key="DockTabRootSelected" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,1,0" />
    </Style>

    <Style x:Key="DockTabText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
        <Setter Property="FontSize" Value="12" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <Style x:Key="DockTabTextSelected" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}" />
        <Setter Property="FontSize" Value="12" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <Style x:Key="DockAccent" TargetType="Rectangle">
        <Setter Property="Fill" Value="{ThemeResource AccentFillColorDefaultBrush}" />
    </Style>

    <Style x:Key="DockSplitterLine" TargetType="Rectangle">
        <Setter Property="Fill" Value="{ThemeResource SolidBackgroundFillColorBaseAltBrush}" />
    </Style>

    <Style x:Key="DockIconButton" TargetType="Button">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderThickness" Value="0" />
        <Setter Property="Padding" Value="0" />
        <Setter Property="MinWidth" Value="0" />
        <Setter Property="Width" Value="{ThemeResource AppHeaderButtonWidth}" />
        <Setter Property="Height" Value="{ThemeResource AppHeaderButtonHeight}" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
    </Style>

    <Style x:Key="DockTabCloseButton" TargetType="Button">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderThickness" Value="0" />
        <Setter Property="Padding" Value="0" />
        <Setter Property="MinWidth" Value="0" />
        <Setter Property="Width" Value="18" />
        <Setter Property="Height" Value="18" />
        <Setter Property="IsTabStop" Value="False" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
    </Style>

    <Style x:Key="DockTitleButton" TargetType="ToggleButton">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderThickness" Value="0" />
        <Setter Property="Padding" Value="8,0" />
        <Setter Property="MinWidth" Value="32" />
        <Setter Property="Height" Value="28" />
        <Setter Property="VerticalAlignment" Value="Center" />
    </Style>

    <Style x:Key="DockPanel" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorQuarternaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource AccentFillColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="1" />
        <Setter Property="CornerRadius" Value="{ThemeResource AppPaneCornerRadius}" />
        <Setter Property="Padding" Value="14,10" />
    </Style>

    <Style x:Key="DockSwitcherItem" TargetType="Border">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="CornerRadius" Value="4" />
        <Setter Property="Padding" Value="{ThemeResource AppRowPadding}" />
    </Style>

    <Style x:Key="DockSwitcherItemSelected" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource AccentFillColorDefaultBrush}" />
        <Setter Property="CornerRadius" Value="4" />
        <Setter Property="Padding" Value="{ThemeResource AppRowPadding}" />
    </Style>

    <Style x:Key="DockSwitcherText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}" />
        <Setter Property="FontFamily" Value="{ThemeResource AppMenuFontFamily}" />
        <Setter Property="FontSize" Value="{ThemeResource AppMenuFontSize}" />
    </Style>

    <Style x:Key="DockSwitcherTextSelected" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextOnAccentFillColorPrimaryBrush}" />
        <Setter Property="FontFamily" Value="{ThemeResource AppMenuFontFamily}" />
        <Setter Property="FontSize" Value="{ThemeResource AppMenuFontSize}" />
    </Style>

    <Style x:Key="DockHeading" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
        <Setter Property="FontSize" Value="12" />
        <Setter Property="FontWeight" Value="SemiBold" />
        <Setter Property="Margin" Value="8,6,8,4" />
    </Style>

    <Style x:Key="DockEdgeStrip" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorSecondaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BackgroundSizing" Value="OuterBorderEdge" />
    </Style>

    <Style x:Key="DockSlideOut" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource SurfaceStrokeColorFlyoutBrush}" />
        <Setter Property="BorderThickness" Value="1" />
        <Setter Property="CornerRadius" Value="{ThemeResource AppPaneCornerRadius}" />
        <Setter Property="BackgroundSizing" Value="OuterBorderEdge" />
    </Style>

    <Style x:Key="DockSlideGripLine" TargetType="Rectangle">
        <Setter Property="Fill" Value="{ThemeResource AccentFillColorDefaultBrush}" />
        <Setter Property="Opacity" Value="0.7" />
    </Style>
</ResourceDictionary>)";

        xaml::ResourceDictionary& Dictionary()
        {
            static xaml::ResourceDictionary dictionary{ nullptr };
            return dictionary;
        }
    }

    void InstallDockResources()
    {
        if (Dictionary())
        {
            return;
        }

        // The appearance keys first: the styles below read some of them.
        InstallAppearanceResources(Appearance{});
        try
        {
            Dictionary() = xaml::Markup::XamlReader::Load(ResourcesXaml).as<xaml::ResourceDictionary>();
        }
        catch (winrt::hresult_error const& e)
        {
            // Nothing to fall back to: the windows can't be drawn without these. Say why first.
            ReportResourceError(std::format(L"The docking styles didn't load (0x{:08X} {}).", static_cast<uint32_t>(e.code()), std::wstring(e.message())));
            throw;
        }

        xaml::Application::Current().Resources().MergedDictionaries().Append(Dictionary());
    }

    _Use_decl_annotations_
    xaml::Style DockStyle(wchar_t const* key)
    {
        InstallDockResources();
        return Dictionary().Lookup(winrt::box_value(key)).as<xaml::Style>();
    }

    _Use_decl_annotations_
    controls::FontIcon MakeIcon(wchar_t const* glyph, double size)
    {
        controls::FontIcon icon;
        icon.Glyph(glyph);
        icon.FontFamily(media::FontFamily(L"Segoe Fluent Icons"));
        icon.FontSize(size);
        return icon;
    }
}
