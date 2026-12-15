// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ShellInformationCommands.h"
#include "StringResources.h"
#include "ThirdPartyNotices.h"
#include "DialogSizing.h"
#include "resource.h"

namespace midisequencer
{
    namespace xaml = winrt::Microsoft::UI::Xaml;
    namespace controls = xaml::Controls;

    struct ShellInformationCommands::State
    {
        bool Closed{};
        bool AboutHostClosed{};
        controls::ContentDialog About{ nullptr };
        CommandCompletion AboutCompletion{};
    };

    namespace
    {
        constexpr wchar_t HelpUrl[]{ L"https://microsoft.github.io/MIDI/tools/midisequencer/" };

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
            auto const headingText = resources::GetString(L"ShellAboutNoticesHeading");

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
            xaml::Automation::AutomationProperties::SetAutomationId(scroller, L"ApplicationAboutNotices");
            xaml::Automation::AutomationProperties::SetName(scroller, headingText);
            xaml::Automation::AutomationProperties::SetAutomationId(text, L"ApplicationAboutNoticesText");

            auto const notices = midiapp::LoadThirdPartyNotices(nullptr, IDR_THIRD_PARTY_NOTICES);
            if (SUCCEEDED(notices.Error))
            {
                text.Text(notices.Text);
            }
            else
            {
                LOG_HR_MSG(notices.Error, "The third-party notices built into the app couldn't be read.");
                text.Text(resources::FormatString(L"ShellAboutNoticesUnavailable",
                    std::format(L"0x{:08X}", static_cast<uint32_t>(notices.Error))));
            }

            panel.Children().Append(card);
        }

        void CompleteAfterException(
            _In_ CommandCompletion const& complete,
            _In_ bool closing,
            _In_ wchar_t const* message,
            _In_ wchar_t const* detail) noexcept
        {
            try
            {
                complete(closing ? CommandCanceled(CanceledReason::Closing) : CommandFailed(message, detail));
            }
            CATCH_LOG()
        }
    }

    ShellInformationCommands::ShellInformationCommands() : m_state(std::make_shared<State>())
    {
    }

    ShellInformationCommands::~ShellInformationCommands()
    {
        Close();
    }

    _Use_decl_annotations_
    void ShellInformationCommands::OpenHelp(CommandCompletion complete) const
    {
        OpenHelpAsync(m_state, std::move(complete));
    }

    _Use_decl_annotations_
    void ShellInformationCommands::ShowAbout(xaml::XamlRoot const& root, CommandCompletion complete) const
    {
        ShowAboutAsync(m_state, root, std::move(complete));
    }

    _Use_decl_annotations_
    winrt::fire_and_forget ShellInformationCommands::OpenHelpAsync(std::shared_ptr<State> state, CommandCompletion complete)
    {
        try
        {
            if (state->Closed)
            {
                complete(CommandCanceled(CanceledReason::Closing));
                co_return;
            }

            auto const opened = co_await winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri{ HelpUrl });
            if (state->Closed)
            {
                complete(CommandCanceled(CanceledReason::Closing));
            }
            else if (opened)
            {
                complete(CommandDone());
            }
            else
            {
                complete(CommandFailed(L"ShellHelpFailed", L"The system declined to open the Sequencer guide."));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            CompleteAfterException(complete, state->Closed, L"ShellHelpFailed", L"Opening the Sequencer guide failed.");
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget ShellInformationCommands::ShowAboutAsync(
        std::shared_ptr<State> state, xaml::XamlRoot root, CommandCompletion complete)
    {
        try
        {
            if (state->Closed)
            {
                complete(CommandCanceled(CanceledReason::Closing));
                co_return;
            }
            if (root == nullptr || root.Content() == nullptr)
            {
                complete(CommandNotAvailable(L"ShellHostUnavailable"));
                co_return;
            }
            if (state->About != nullptr)
            {
                complete(CommandNotAvailable(L"ShellAboutAlreadyOpen"));
                co_return;
            }

            controls::TextBlock text{};
            text.Text(resources::GetString(L"ShellAboutBody"));
            text.TextWrapping(xaml::TextWrapping::Wrap);
            xaml::Automation::AutomationProperties::SetAutomationId(text, L"ApplicationAboutText");

            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Children().Append(text);
            AddNotices(panel);

            auto const space = midiapp::DialogContentSpace(root);
            controls::ScrollViewer scroller{};
            scroller.Content(panel);
            scroller.Width((std::min)(AboutContentWidth, static_cast<double>(space.Width)));
            scroller.MaxHeight((std::min)(AboutContentMaxHeight, static_cast<double>(space.Height)));
            scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

            controls::ContentDialog dialog{};
            dialog.XamlRoot(root);
            midiapp::LetDialogGrow(dialog);
            dialog.Title(winrt::box_value(resources::GetString(L"ShellAboutTitle")));
            dialog.Content(scroller);
            dialog.CloseButtonText(resources::GetString(L"DialogClose"));
            dialog.DefaultButton(controls::ContentDialogButton::Close);
            if (auto content = root.Content().try_as<xaml::FrameworkElement>())
            {
                dialog.RequestedTheme(content.ActualTheme());
            }
            xaml::Automation::AutomationProperties::SetAutomationId(dialog, L"ApplicationAboutDialog");
            xaml::Automation::AutomationProperties::SetName(dialog, resources::GetString(L"ShellAboutTitle"));

            state->About = dialog;
            state->AboutCompletion = complete;
            state->AboutHostClosed = false;
            auto finished = wil::scope_exit([state]() noexcept
                {
                    state->About = nullptr;
                    state->AboutCompletion = {};
                    state->AboutHostClosed = false;
                });
            co_await dialog.ShowAsync();
            auto const closing = state->Closed || state->AboutHostClosed;
            finished.reset();
            complete(closing ? CommandCanceled(CanceledReason::Closing) : CommandDone());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            CompleteAfterException(complete, state->Closed, L"ShellAboutFailed", L"Showing application information failed.");
        }
    }

    void ShellInformationCommands::DismissAbout() noexcept
    {
        auto complete = std::exchange(m_state->AboutCompletion, {});
        m_state->AboutHostClosed = true;
        try
        {
            if (auto dialog = m_state->About)
            {
                dialog.Hide();
            }
        }
        CATCH_LOG()
        try
        {
            complete(CommandCanceled(CanceledReason::Closing));
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void ShellInformationCommands::DismissForRoot(xaml::XamlRoot const& root) noexcept
    {
        try
        {
            if (m_state->About != nullptr && m_state->About.XamlRoot() == root)
            {
                DismissAbout();
            }
        }
        CATCH_LOG()
    }

    void ShellInformationCommands::Close() noexcept
    {
        if (std::exchange(m_state->Closed, true))
        {
            return;
        }
        DismissAbout();
    }
}
