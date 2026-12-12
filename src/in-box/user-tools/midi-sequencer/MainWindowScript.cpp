// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DockManager.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;
namespace script = ::midi::scripting;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        foundation::IAsyncAction NextScriptTurn()
        {
            // Only the timer waits elsewhere; the caller resumes in its UI apartment.
            co_await winrt::resume_after(std::chrono::milliseconds(16));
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
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the script.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowScriptEditor(seq::CommandContext context, seq::CommandCompletion complete)
    {
        auto const lifetime = get_strong();
        auto const root = m_shellCommandTargets.Resolve(context.ShellTarget);
        if (!IsShellCommandTargetCurrent(context, root) || !m_dockManager)
        {
            complete(seq::CommandNotAvailable(L"ShellHostUnavailable"));
            return;
        }
        auto const manager = m_dockManager.get();
        THROW_HR_IF(E_FAIL, !manager->OpenPane(L"pane.script"));
        if (m_closing || manager != m_dockManager.get())
        {
            complete(seq::CommandCanceled(seq::CanceledReason::Closing));
            return;
        }
        manager->FocusPane(L"pane.script");
        complete(seq::CommandDone());
    }

    xaml::UIElement MainWindow::CreateScriptPane()
    {
        auto const generation = ++m_scriptViewGeneration;
        auto const weak = get_weak();
        controls::Grid panel;
        panel.Padding(xaml::Thickness{ 12, 12, 12, 12 });
        panel.RowSpacing(8);
        for (auto const height : { 0.0, 2.0, 0.0, 1.0 })
        {
            controls::RowDefinition row;
            row.Height(height == 0 ? xaml::GridLengthHelper::Auto() :
                xaml::GridLength{ height, xaml::GridUnitType::Star });
            panel.RowDefinitions().Append(row);
        }
        controls::TextBlock help;
        help.TextWrapping(xaml::TextWrapping::Wrap);
        help.Text(res::GetString(L"ScriptInstructions"));
        panel.Children().Append(help);

        controls::TextBox input;
        input.Header(box_value(res::GetString(L"ScriptSource")));
        input.AcceptsReturn(true);
        input.TextWrapping(xaml::TextWrapping::Wrap);
        input.MinHeight(80);
        input.MaxLength(static_cast<int32_t>(script::CommandScript::MaximumSource));
        input.Text(m_scriptSource);
        input.PlaceholderText(L"midi.print(midi.list().map(c => c.id).join('\\n'));");
        automation::AutomationProperties::SetAutomationId(input, L"script.source");
        controls::Grid::SetRow(input, 1);
        panel.Children().Append(input);
        m_scriptSourceBox = winrt::make_weak(input);
        input.TextChanged([weak, generation](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto window = weak.get(); window && !window->m_closing && generation == window->m_scriptViewGeneration)
                {
                    window->m_scriptSource = sender.as<controls::TextBox>().Text();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to keep the script text.")
        });

        controls::StackPanel actions;
        actions.Spacing(6);
        controls::CheckBox edits;
        edits.Content(box_value(res::GetString(L"ScriptAllowEdits")));
        edits.IsChecked(m_scriptAllowEdits);
        automation::AutomationProperties::SetAutomationId(edits, L"script.allowEdits");
        auto const editChoice = [weak, generation](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto window = weak.get(); window && !window->m_closing && !window->m_scriptRun &&
                    generation == window->m_scriptViewGeneration)
                {
                    window->m_scriptAllowEdits = sender.as<controls::CheckBox>().IsChecked().GetBoolean();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to keep the script edit choice.")
        };
        edits.Checked(editChoice);
        edits.Unchecked(editChoice);
        m_scriptEditChoice = winrt::make_weak(edits);
        actions.Children().Append(edits);
        controls::StackPanel buttons;
        buttons.Orientation(controls::Orientation::Horizontal);
        buttons.Spacing(8);
        controls::Button run;
        run.Content(box_value(res::GetString(L"ScriptRun")));
        automation::AutomationProperties::SetAutomationId(run, L"script.run@pane.script");
        run.Click([weak, generation](auto&&, auto&&)
        {
            if (auto window = weak.get(); window && !window->m_closing && generation == window->m_scriptViewGeneration)
            {
                window->RunScript();
            }
        });
        m_scriptStartButton = winrt::make_weak(run);
        buttons.Children().Append(run);
        controls::Button stop;
        stop.Content(box_value(res::GetString(L"ScriptStopTitle")));
        automation::AutomationProperties::SetAutomationId(stop, L"script.stop@pane.script");
        stop.Click([weak, generation](auto&&, auto&&)
        {
            if (auto window = weak.get(); window && !window->m_closing && generation == window->m_scriptViewGeneration)
            {
                window->CloseScriptUi();
            }
        });
        m_scriptStopButton = winrt::make_weak(stop);
        buttons.Children().Append(stop);
        actions.Children().Append(buttons);
        controls::Grid::SetRow(actions, 2);
        panel.Children().Append(actions);

        controls::TextBox output;
        output.Header(box_value(res::GetString(L"ScriptOutput")));
        output.IsReadOnly(true);
        output.AcceptsReturn(true);
        output.TextWrapping(xaml::TextWrapping::Wrap);
        output.MinHeight(64);
        output.Text(m_scriptTranscript);
        automation::AutomationProperties::SetAutomationId(output, L"script.output");
        controls::Grid::SetRow(output, 3);
        panel.Children().Append(output);
        m_scriptOutputBox = winrt::make_weak(output);
        RefreshScriptUi();
        return panel;
    }

    void MainWindow::RefreshScriptUi() noexcept
    {
        try
        {
            auto const running = m_scriptRun != nullptr;
            if (auto const input = m_scriptSourceBox.get()) { input.IsReadOnly(running); }
            if (auto const edits = m_scriptEditChoice.get())
            {
                edits.IsEnabled(!running);
                edits.IsChecked(m_scriptAllowEdits);
            }
            if (auto const run = m_scriptStartButton.get()) { run.IsEnabled(!running); }
            if (auto const stop = m_scriptStopButton.get()) { stop.IsEnabled(running); }
            if (auto const output = m_scriptOutputBox.get(); output && output.Text() != m_scriptTranscript)
            {
                output.Text(m_scriptTranscript);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the script pane.")
    }

    winrt::fire_and_forget MainWindow::RunScript()
    {
        auto const lifetime = get_strong();
        if (m_closing || m_scriptRun) { co_return; }
        try
        {
            auto cleanup = wil::scope_exit([this]() noexcept { m_scriptRun.reset(); RefreshScriptUi(); });
            auto const document = m_document.Id();
            auto const level = m_scriptAllowEdits ? seq::RequestLevel::Edit : seq::RequestLevel::Play;
            m_scriptAllowEdits = false;
            auto policy = seq::MakeRequestPolicy(level,
                [weak = get_weak()]()
                {
                    auto const window = weak.get();
                    return window && !window->m_closing ? std::to_wstring(window->m_document.Id()) : std::wstring{};
                },
                [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; });
            m_scriptRun = std::make_unique<script::CommandScript>(m_commandRegistry, std::move(policy),
                std::to_wstring(document), m_scriptSource);
            m_scriptTranscript = res::GetString(L"ScriptRunning");
            RefreshScriptUi();
            script::ScriptState state{};
            do
            {
                co_await NextScriptTurn();
                if (m_closing || m_document.Id() != document) { m_scriptRun->Cancel(); }
                state = m_scriptRun->Advance();
                m_scriptTranscript = m_scriptRun->Output();
                if (state == script::ScriptState::Running)
                {
                    m_scriptTranscript.append(res::GetString(L"ScriptRunning"));
                    RefreshScriptUi();
                }
            } while (state == script::ScriptState::Running);

            m_scriptTranscript.append(res::GetString(StatusKey(state)));
            if (!m_scriptRun->Error().empty()) { m_scriptTranscript.append(L"\n").append(m_scriptRun->Error()); }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try
            {
                m_scriptTranscript = res::GetString(L"ScriptFailed");
                RefreshScriptUi();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a script failure.")
        }
    }
}
