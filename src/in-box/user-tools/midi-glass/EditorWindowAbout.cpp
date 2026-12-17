// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Help > About: what the app is, and the third-party notices built into it.

#include "pch.h"
#include "EditorWindow.xaml.h"

#include "DialogSizing.h"
#include "StringResources.h"
#include "ThirdPartyNotices.h"
#include "resource.h"

namespace resources = ::midiglass::resources;

namespace winrt::midiglass::implementation
{
    namespace
    {
        // The notices scroll on their own, inside content no bigger than this, so the app
        // information above them stays in view.
        constexpr double AboutContentWidth{ 640.0 };
        constexpr double AboutContentMaxHeight{ 600.0 };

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

        // The heading and card for the notices built into the app, or for why they can't be shown.
        void AddNotices(_In_ controls::StackPanel const& panel)
        {
            auto const headingText = resources::GetString(L"AboutNoticesHeading");

            controls::TextBlock heading{};
            heading.Text(headingText);
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            heading.TextWrapping(xaml::TextWrapping::Wrap);
            heading.Margin(xaml::Thickness{ 0, 8, 0, 0 });
            xaml::Automation::AutomationProperties::SetHeadingLevel(heading, xaml::Automation::Peers::AutomationHeadingLevel::Level2);
            panel.Children().Append(heading);

            auto const card = xaml::Markup::XamlReader::Load(NoticesXaml).as<controls::Border>();
            auto const scroller = card.Child().as<controls::ScrollViewer>();
            auto const text = scroller.Content().as<controls::TextBlock>();
            xaml::Automation::AutomationProperties::SetAutomationId(scroller, L"AboutNotices");
            xaml::Automation::AutomationProperties::SetName(scroller, headingText);
            xaml::Automation::AutomationProperties::SetAutomationId(text, L"AboutNoticesText");

            auto const notices = ::midiapp::LoadThirdPartyNotices(nullptr, IDR_THIRD_PARTY_NOTICES);

            if (SUCCEEDED(notices.Error))
            {
                text.Text(notices.Text);
            }
            else
            {
                LOG_HR_MSG(notices.Error, "The third-party notices built into the app couldn't be read.");
                text.Text(resources::FormatString(L"AboutNoticesUnavailable",
                    std::format(L"0x{:08X}", static_cast<uint32_t>(notices.Error))));
            }

            panel.Children().Append(card);
        }
    }

    winrt::fire_and_forget EditorWindow::ShowAboutAsync()
    {
        auto strong = get_strong();

        try
        {
            auto const root = AskingRoot();

            // One dialog at a time: a second ContentDialog on the same window fails to open.
            if (m_closing || m_openDialog != nullptr || root == nullptr)
            {
                co_return;
            }

            controls::TextBlock text{};
            text.Text(resources::GetString(L"AboutBody"));
            text.TextWrapping(xaml::TextWrapping::Wrap);
            text.IsTextSelectionEnabled(true);
            xaml::Automation::AutomationProperties::SetAutomationId(text, L"AboutText");

            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Children().Append(text);
            AddNotices(panel);

            auto const space = ::midiapp::DialogContentSpace(root);
            controls::ScrollViewer scroller{};
            scroller.Content(panel);
            scroller.Width((std::min)(AboutContentWidth, static_cast<double>(space.Width)));
            scroller.MaxHeight((std::min)(AboutContentMaxHeight, static_cast<double>(space.Height)));
            scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

            controls::ContentDialog dialog{};
            ShowOnAskingRoot(dialog);
            ::midiapp::LetDialogGrow(dialog);
            dialog.Title(box_value(resources::GetString(L"AboutTitle")));
            dialog.Content(scroller);
            dialog.CloseButtonText(resources::GetString(L"AboutCloseButton"));
            dialog.DefaultButton(controls::ContentDialogButton::Close);
            xaml::Automation::AutomationProperties::SetAutomationId(dialog, L"AboutDialog");
            xaml::Automation::AutomationProperties::SetName(dialog, resources::GetString(L"AboutTitle"));

            m_openDialog = dialog.ShowAsync();
            co_await m_openDialog;
            m_openDialog = nullptr;
        }
        catch (...)
        {
            m_openDialog = nullptr;
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show information about the app.");
        }
    }
}
