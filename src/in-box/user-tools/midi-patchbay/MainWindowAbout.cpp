// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Help > About: what the app is, and the third-party notices built into it.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogSizing.h"
#include "StringResources.h"
#include "ThirdPartyNotices.h"
#include "resource.h"

using namespace winrt::Microsoft::UI::Xaml;

namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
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
        void AddNotices(_In_ Controls::StackPanel const& panel)
        {
            auto const headingText = resources::GetString(L"AboutNoticesHeading");

            Controls::TextBlock heading{};
            heading.Text(headingText);
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            heading.TextWrapping(TextWrapping::Wrap);
            heading.Margin(Thickness{ 0, 8, 0, 0 });
            Automation::AutomationProperties::SetHeadingLevel(heading, Automation::Peers::AutomationHeadingLevel::Level2);
            panel.Children().Append(heading);

            auto const card = Markup::XamlReader::Load(NoticesXaml).as<Controls::Border>();
            auto const scroller = card.Child().as<Controls::ScrollViewer>();
            auto const text = scroller.Content().as<Controls::TextBlock>();
            Automation::AutomationProperties::SetAutomationId(scroller, L"AboutNotices");
            Automation::AutomationProperties::SetName(scroller, headingText);
            Automation::AutomationProperties::SetAutomationId(text, L"AboutNoticesText");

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

    winrt::fire_and_forget MainWindow::ShowAboutAsync()
    {
        auto strong = get_strong();

        try
        {
            auto const root = AskingRoot();

            // One at a time: the command does nothing while it's open.
            if (m_closing || root == nullptr || m_aboutDialog != nullptr)
            {
                co_return;
            }

            Controls::TextBlock text{};
            text.Text(resources::GetString(L"AboutBody"));
            text.TextWrapping(TextWrapping::Wrap);
            Automation::AutomationProperties::SetAutomationId(text, L"AboutText");

            Controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Children().Append(text);
            AddNotices(panel);

            auto const space = ::midiapp::DialogContentSpace(root);
            Controls::ScrollViewer scroller{};
            scroller.Content(panel);
            scroller.Width((std::min)(AboutContentWidth, static_cast<double>(space.Width)));
            scroller.MaxHeight((std::min)(AboutContentMaxHeight, static_cast<double>(space.Height)));
            scroller.HorizontalScrollBarVisibility(Controls::ScrollBarVisibility::Disabled);
            scroller.VerticalScrollBarVisibility(Controls::ScrollBarVisibility::Auto);

            Controls::ContentDialog dialog{};
            dialog.XamlRoot(root);

            // A dialog made in code gets the old look unless it's given the default style.
            if (auto const style = Application::Current().Resources().TryLookup(winrt::box_value(L"DefaultContentDialogStyle")))
            {
                dialog.Style(style.try_as<Style>());
            }

            ::midiapp::LetDialogGrow(dialog);
            if (auto const content = root.Content().try_as<FrameworkElement>())
            {
                dialog.RequestedTheme(content.ActualTheme());
            }

            dialog.Title(winrt::box_value(resources::GetString(L"AboutTitle")));
            dialog.Content(scroller);
            dialog.CloseButtonText(resources::GetString(L"AboutCloseButton"));
            dialog.DefaultButton(Controls::ContentDialogButton::Close);
            Automation::AutomationProperties::SetAutomationId(dialog, L"AboutDialog");
            Automation::AutomationProperties::SetName(dialog, resources::GetString(L"AboutTitle"));

            m_aboutDialog = dialog;
            auto forget = wil::scope_exit([this]() noexcept { m_aboutDialog = nullptr; });

            co_await dialog.ShowAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show information about the app.")
    }
}
