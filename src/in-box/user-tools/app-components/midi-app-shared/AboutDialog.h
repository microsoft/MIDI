// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <functional>

#include "DialogPlacement.h"
#include "DialogSizing.h"
#include "ThirdPartyNotices.h"

// The About dialog every tool shows from Help > About: what the tool is, and the third-party
// notices built into it. The tool supplies the words, from its own resources, and shows it.
namespace midiapp
{
    struct AboutDialogText
    {
        winrt::hstring Title;
        winrt::hstring Body;
        winrt::hstring NoticesHeading;
        winrt::hstring CloseButton;

        // Why the notices can't be shown, given the error code as text ("0x80070002").
        std::function<winrt::hstring(std::wstring const&)> NoticesUnavailable;
    };

    namespace about
    {
        // The notices scroll on their own, inside content no bigger than this, so the tool's
        // information above them stays in view.
        constexpr double ContentWidth{ 640.0 };
        constexpr double ContentMaxHeight{ 600.0 };

        // A card holding the notices. Its scroller takes focus, so the arrow and page keys scroll
        // the notices, and the text can be selected and copied.
        constexpr wchar_t NoticesXaml[]{ LR"(<Border xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        Background="{ThemeResource CardBackgroundFillColorDefaultBrush}"
        BorderBrush="{ThemeResource CardStrokeColorDefaultBrush}"
        BorderThickness="1"
        CornerRadius="4">
    <ScrollViewer MaxHeight="260"
                  Padding="12,8"
                  IsTabStop="True"
                  HorizontalScrollBarVisibility="Disabled"
                  VerticalScrollBarVisibility="Auto">
        <TextBlock FontFamily="Cascadia Mono, Consolas"
                   FontSize="12"
                   TextWrapping="Wrap"
                   IsTextSelectionEnabled="True" />
    </ScrollViewer>
</Border>)" };

        // The heading and card for the notices built into the tool, or for why they can't be shown.
        inline void AddNotices(
            _In_ winrt::Microsoft::UI::Xaml::Controls::StackPanel const& panel,
            _In_ AboutDialogText const& words,
            _In_ uint16_t noticesResourceId)
        {
            namespace xaml = winrt::Microsoft::UI::Xaml;
            namespace controls = winrt::Microsoft::UI::Xaml::Controls;

            controls::TextBlock heading{};
            heading.Text(words.NoticesHeading);
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            heading.TextWrapping(xaml::TextWrapping::Wrap);
            heading.Margin(xaml::Thickness{ 0, 8, 0, 0 });
            xaml::Automation::AutomationProperties::SetHeadingLevel(heading, xaml::Automation::Peers::AutomationHeadingLevel::Level2);
            panel.Children().Append(heading);

            auto const card = xaml::Markup::XamlReader::Load(NoticesXaml).as<controls::Border>();
            auto const scroller = card.Child().as<controls::ScrollViewer>();
            auto const text = scroller.Content().as<controls::TextBlock>();
            xaml::Automation::AutomationProperties::SetAutomationId(scroller, L"AboutNotices");
            xaml::Automation::AutomationProperties::SetName(scroller, words.NoticesHeading);
            xaml::Automation::AutomationProperties::SetAutomationId(text, L"AboutNoticesText");

            auto const notices = LoadThirdPartyNotices(nullptr, noticesResourceId);

            if (SUCCEEDED(notices.Error))
            {
                text.Text(notices.Text);
            }
            else
            {
                LOG_HR_MSG(notices.Error, "The third-party notices built into the app couldn't be read.");

                auto const code = std::format(L"0x{:08X}", static_cast<uint32_t>(notices.Error));
                text.Text(words.NoticesUnavailable ? words.NoticesUnavailable(code) : winrt::hstring{ code });
            }

            panel.Children().Append(card);
        }
    }

    // The dialog, placed on root and ready to show. The caller keeps one open at a time.
    inline winrt::Microsoft::UI::Xaml::Controls::ContentDialog MakeAboutDialog(
        _In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root,
        _In_ AboutDialogText const& words,
        _In_ uint16_t noticesResourceId)
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = winrt::Microsoft::UI::Xaml::Controls;

        controls::TextBlock text{};
        text.Text(words.Body);
        text.TextWrapping(xaml::TextWrapping::Wrap);
        text.IsTextSelectionEnabled(true);
        xaml::Automation::AutomationProperties::SetAutomationId(text, L"AboutText");

        controls::StackPanel panel{};
        panel.Spacing(8);
        panel.Children().Append(text);
        about::AddNotices(panel, words, noticesResourceId);

        auto const space = DialogContentSpace(root);
        controls::ScrollViewer scroller{};
        scroller.Content(panel);
        scroller.Width((std::min)(about::ContentWidth, static_cast<double>(space.Width)));
        scroller.MaxHeight((std::min)(about::ContentMaxHeight, static_cast<double>(space.Height)));
        scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

        controls::ContentDialog dialog{};
        PlaceDialog(dialog, root);
        LetDialogGrow(dialog);
        dialog.Title(winrt::box_value(words.Title));
        dialog.Content(scroller);
        dialog.CloseButtonText(words.CloseButton);
        dialog.DefaultButton(controls::ContentDialogButton::Close);
        xaml::Automation::AutomationProperties::SetAutomationId(dialog, L"AboutDialog");
        xaml::Automation::AutomationProperties::SetName(dialog, words.Title);

        return dialog;
    }
}
