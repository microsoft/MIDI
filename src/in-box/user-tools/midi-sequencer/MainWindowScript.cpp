// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;
namespace script = ::midi::scripting;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        foundation::IAsyncAction NextScriptTurn()
        {
            // Awaiting this action returns to the caller's UI apartment. Only the timer waits
            // elsewhere; neither JavaScript nor commands ever run there.
            co_await winrt::resume_after(std::chrono::milliseconds(16));
        }

        controls::ContentDialog ScriptDialog(_In_ xaml::XamlRoot const& root, _In_ std::wstring_view title)
        {
            controls::ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.Title(box_value(res::GetString(title)));
            dialog.RequestedTheme(root.Content().as<xaml::FrameworkElement>().ActualTheme());
            return dialog;
        }

        std::wstring_view StatusKey(_In_ script::ScriptState state)
        {
            switch (state)
            {
            case script::ScriptState::Done: return L"ScriptDone";
            case script::ScriptState::Canceled: return L"ScriptCanceled";
            case script::ScriptState::TimedOut: return L"ScriptTimedOut";
            case script::ScriptState::TooLarge: return L"ScriptTooLarge";
            default: return L"ScriptFailed";
            }
        }
    }

    void MainWindow::CloseScriptUi() noexcept
    {
        try
        {
            if (m_scriptRun) { m_scriptRun->Cancel(); }
            if (m_scriptDialog) { m_scriptDialog.Hide(); }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the script.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ShowScriptEditor(seq::CommandContext context, seq::CommandCompletion complete)
    {
        auto const lifetime = get_strong();
        try
        {
            if (m_scriptDialog || m_scriptRun)
            {
                complete(seq::CommandNotAvailable(L"ScriptAlreadyOpen"));
                co_return;
            }
            auto const root = m_shellCommandTargets.Resolve(context.ShellTarget);
            if (!IsShellCommandTargetCurrent(context, root) || !root.Content())
            {
                complete(seq::CommandNotAvailable(L"ShellHostUnavailable"));
                co_return;
            }
            auto const host = root.Content().as<xaml::FrameworkElement>();
            auto unloaded = std::make_shared<bool>(false);
            auto revoked = host.Unloaded(auto_revoke, [weak = get_weak(), unloaded](auto&&, auto&&) noexcept
            {
                *unloaded = true;
                if (auto window = weak.get()) { window->CloseScriptUi(); }
            });
            auto cleanup = wil::scope_exit([this]() noexcept { m_scriptDialog = nullptr; m_scriptRun.reset(); });
            controls::StackPanel panel;
            panel.Spacing(8);
            controls::TextBlock help;
            help.TextWrapping(xaml::TextWrapping::Wrap);
            help.Text(res::GetString(L"ScriptInstructions"));
            panel.Children().Append(help);
            controls::TextBox input;
            input.Header(box_value(res::GetString(L"ScriptSource")));
            input.AcceptsReturn(true);
            input.TextWrapping(xaml::TextWrapping::Wrap);
            input.MinHeight(120);
            input.MaxHeight(260);
            input.MaxLength(static_cast<int32_t>(script::CommandScript::MaximumSource));
            input.Text(m_scriptSource);
            input.PlaceholderText(L"midi.print(midi.list().map(c => c.id).join('\\n'));");
            panel.Children().Append(input);
            controls::CheckBox edits;
            edits.Content(box_value(res::GetString(L"ScriptAllowEdits")));
            panel.Children().Append(edits);
            auto editor = ScriptDialog(root, L"ScriptRunTitle");
            editor.Content(panel);
            editor.PrimaryButtonText(res::GetString(L"ScriptRun"));
            editor.CloseButtonText(res::GetString(L"DialogCancel"));
            m_scriptDialog = editor;
            auto const choice = co_await editor.ShowAsync();
            if (m_closing || *unloaded) { complete(seq::CommandCanceled(seq::CanceledReason::Closing)); co_return; }
            m_scriptSource = input.Text();
            if (choice != controls::ContentDialogResult::Primary)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Person));
                co_return;
            }
            auto policy = seq::MakeRequestPolicy(
                edits.IsChecked().GetBoolean() ? seq::RequestLevel::Edit : seq::RequestLevel::Play,
                [weak = get_weak()]()
                {
                    auto const window = weak.get();
                    return window && !window->m_closing ? std::to_wstring(window->m_document.Id()) : std::wstring{};
                },
                [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; });
            m_scriptRun = std::make_unique<script::CommandScript>(m_commandRegistry, std::move(policy),
                std::to_wstring(context.Document), m_scriptSource);
            m_scriptDialog = nullptr;
            script::ScriptState state{};
            do
            {
                co_await NextScriptTurn();
                if (m_closing || *unloaded || !IsShellCommandTargetCurrent(context, root))
                {
                    m_scriptRun->Cancel();
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }
                state = m_scriptRun->Advance();
            } while (state == script::ScriptState::Running);

            auto const key = StatusKey(state);
            std::wstring transcript{ m_scriptRun->Output() };
            transcript.append(res::GetString(key));
            if (!m_scriptRun->Error().empty()) { transcript.append(L"\n").append(m_scriptRun->Error()); }
            controls::TextBlock text;
            text.IsTextSelectionEnabled(true);
            text.TextWrapping(xaml::TextWrapping::Wrap);
            text.Text(transcript);
            controls::ScrollViewer scroll;
            scroll.MaxHeight(320);
            scroll.Content(text);
            auto result = ScriptDialog(root, L"ScriptOutput");
            result.Content(scroll);
            result.CloseButtonText(res::GetString(L"DialogClose"));
            m_scriptDialog = result;
            m_scriptRun.reset();
            co_await result.ShowAsync();
            complete(m_closing || *unloaded ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                state == script::ScriptState::Canceled ? seq::CommandCanceled(seq::CanceledReason::Person) :
                state == script::ScriptState::Done ? seq::CommandDone() : seq::CommandFailed(std::wstring{ key }, {}));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try
            {
                if (!m_closing) { ShowMessage(res::GetString(L"ScriptFailed")); }
                complete(seq::CommandFailed(L"ScriptFailed", L"Unable to run the command script."));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a script failure.")
        }
    }
}
