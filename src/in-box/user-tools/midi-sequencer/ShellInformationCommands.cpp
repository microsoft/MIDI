// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ShellInformationCommands.h"
#include "StringResources.h"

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

            controls::ScrollViewer scroller{};
            scroller.Content(text);
            scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

            controls::ContentDialog dialog{};
            dialog.XamlRoot(root);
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
