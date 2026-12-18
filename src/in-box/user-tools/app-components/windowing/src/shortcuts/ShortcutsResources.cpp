// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The shortcuts view's styles, as XAML loaded once, the first time the view is made. Every color
// is a theme resource from WinUI, so light, dark, and high contrast follow Windows with no code.
// Sizes read the app's appearance keys (AppearanceKeys.h), with fallbacks (ShortcutsParts.cpp).

#include "pch.h"
#include "ShortcutsParts.h"

namespace commandkit::ui::parts
{
    namespace
    {
        constexpr wchar_t ResourcesXaml[] = LR"xaml(
<ResourceDictionary
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">

    <Style x:Key="ShortcutsPlainText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}" />
        <Setter Property="FontSize" Value="{ThemeResource AppPaneTextFontSize}" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <Style x:Key="ShortcutsSubtleText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
        <Setter Property="FontSize" Value="{ThemeResource AppPaneTextFontSize}" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <Style x:Key="ShortcutsFaintText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorTertiaryBrush}" />
        <Setter Property="FontSize" Value="{ThemeResource AppStatusBarFontSize}" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <Style x:Key="ShortcutsErrorText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource SystemFillColorCriticalBrush}" />
        <Setter Property="FontSize" Value="{ThemeResource AppPaneTextFontSize}" />
        <Setter Property="VerticalAlignment" Value="Center" />
        <Setter Property="TextTrimming" Value="CharacterEllipsis" />
    </Style>

    <Style x:Key="ShortcutsHeading" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}" />
        <Setter Property="FontSize" Value="{ThemeResource AppStatusBarFontSize}" />
        <Setter Property="FontWeight" Value="SemiBold" />
        <Setter Property="Margin" Value="0,12,0,4" />
    </Style>

    <Style x:Key="ShortcutsTitle" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}" />
        <Setter Property="FontSize" Value="20" />
        <Setter Property="FontWeight" Value="SemiBold" />
        <Setter Property="TextWrapping" Value="Wrap" />
    </Style>

    <Style x:Key="ShortcutsKeycap" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource ControlFillColorSecondaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource ControlStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="1" />
        <Setter Property="CornerRadius" Value="3" />
        <Setter Property="Padding" Value="5,0,5,1" />
        <Setter Property="VerticalAlignment" Value="Center" />
    </Style>

    <Style x:Key="ShortcutsKeycapText" TargetType="TextBlock">
        <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}" />
        <Setter Property="FontSize" Value="11" />
    </Style>

    <Style x:Key="ShortcutsPane" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorBaseBrush}" />
    </Style>

    <Style x:Key="ShortcutsBar" TargetType="Grid">
        <Setter Property="Background" Value="{ThemeResource SolidBackgroundFillColorSecondaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="0,0,0,1" />
        <Setter Property="Padding" Value="{ThemeResource AppBarPadding}" />
        <Setter Property="ColumnSpacing" Value="{ThemeResource AppControlGap}" />
    </Style>

    <Style x:Key="ShortcutsChip" TargetType="ToggleButton">
        <Setter Property="Padding" Value="8,2,8,2" />
        <Setter Property="MinWidth" Value="0" />
        <Setter Property="MinHeight" Value="0" />
        <Setter Property="FontSize" Value="12" />
        <Setter Property="CornerRadius" Value="12" />
        <Setter Property="VerticalAlignment" Value="Center" />
    </Style>

    <Style x:Key="ShortcutsQuietButton" TargetType="Button">
        <Setter Property="Background" Value="Transparent" />
        <Setter Property="BorderThickness" Value="0" />
        <Setter Property="Padding" Value="4" />
        <Setter Property="MinWidth" Value="0" />
        <Setter Property="MinHeight" Value="0" />
        <Setter Property="VerticalAlignment" Value="Center" />
    </Style>

    <Style x:Key="ShortcutsNotice" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SubtleFillColorSecondaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource AccentFillColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="1" />
        <Setter Property="CornerRadius" Value="4" />
        <Setter Property="Padding" Value="8,6,8,6" />
        <Setter Property="Margin" Value="0,6,0,0" />
    </Style>

    <Style x:Key="ShortcutsWarningNotice" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SystemFillColorCautionBackgroundBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource SystemFillColorCautionBrush}" />
        <Setter Property="BorderThickness" Value="1" />
        <Setter Property="CornerRadius" Value="4" />
        <Setter Property="Padding" Value="8,6,8,6" />
        <Setter Property="Margin" Value="0,6,0,0" />
    </Style>

    <Style x:Key="ShortcutsInfoNotice" TargetType="Border">
        <Setter Property="Background" Value="{ThemeResource SubtleFillColorSecondaryBrush}" />
        <Setter Property="BorderBrush" Value="{ThemeResource CardStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="1" />
        <Setter Property="CornerRadius" Value="4" />
        <Setter Property="Padding" Value="8,6,8,6" />
        <Setter Property="Margin" Value="0,6,0,0" />
    </Style>

    <Style x:Key="ShortcutsDivider" TargetType="Border">
        <Setter Property="BorderBrush" Value="{ThemeResource DividerStrokeColorDefaultBrush}" />
        <Setter Property="BorderThickness" Value="1,0,0,0" />
    </Style>
</ResourceDictionary>)xaml";

        xaml::ResourceDictionary& Dictionary()
        {
            static xaml::ResourceDictionary dictionary{ nullptr };
            return dictionary;
        }
    }

    void InstallResources()
    {
        if (Dictionary())
        {
            return;
        }

        InstallAppearanceFallbacks();
        Dictionary() = xaml::Markup::XamlReader::Load(ResourcesXaml).as<xaml::ResourceDictionary>();
        xaml::Application::Current().Resources().MergedDictionaries().Append(Dictionary());
    }

    _Use_decl_annotations_
    xaml::Style PartStyle(wchar_t const* key)
    {
        InstallResources();
        return Dictionary().Lookup(winrt::box_value(key)).as<xaml::Style>();
    }
}
