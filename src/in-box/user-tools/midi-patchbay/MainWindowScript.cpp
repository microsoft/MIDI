// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Script pane: runs a command script the customer pastes in, through the same commands as
// the keys and menus, the way MIDI Sequencer's does. A script acts on this window's patch only,
// and is checked against PatchbayAutomation's rules before each command. It stops when the
// window closes or loses its patch.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "AppSettings.h"
#include "DockManager.h"
#include "HelpText.h"
#include "ThemeBrushes.h"
#include "StringResources.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;
namespace script = ::midi::scripting;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        foundation::IAsyncAction NextScriptTurn()
        {
            // Only the timer waits elsewhere; the caller resumes in its UI apartment.
            co_await winrt::resume_after(std::chrono::milliseconds(16));
        }

        std::wstring_view StatusKey(_In_ script::ScriptState state) noexcept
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

        void DetachFromParent(_In_ xaml::UIElement const& element)
        {
            auto const parent = media::VisualTreeHelper::GetParent(element);

            if (auto const panel = parent.try_as<controls::Panel>())
            {
                uint32_t index{};

                if (panel.Children().IndexOf(element, index))
                {
                    panel.Children().RemoveAt(index);
                }
            }
            else if (auto const border = parent.try_as<controls::Border>())
            {
                border.Child(nullptr);
            }
            else if (auto const presenter = parent.try_as<controls::ContentPresenter>())
            {
                presenter.Content(nullptr);
            }
            else if (auto const content = parent.try_as<controls::ContentControl>())
            {
                content.Content(nullptr);
            }
        }
    }

    xaml::UIElement MainWindow::MakeScriptPane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        if (m_scriptPane != nullptr)
        {
            DetachFromParent(m_scriptPane);
            return m_scriptPane;
        }

        auto const weak = get_weak();

        controls::Grid panel{};
        panel.Padding(xaml::ThicknessHelper::FromLengths(12, 12, 12, 12));
        panel.RowSpacing(8);

        for (auto const height : { 0.0, 2.0, 0.0, 1.0 })
        {
            controls::RowDefinition row{};
            row.Height(height == 0 ? xaml::GridLengthHelper::Auto() :
                xaml::GridLengthHelper::FromValueAndType(height, xaml::GridUnitType::Star));
            panel.RowDefinitions().Append(row);
        }

        panel.Children().Append(::midiapp::MakeHelpText(resources::GetString(L"ScriptInstructions"), patchbay::ThemeBrushes::Current().Get(L"TextFillColorSecondaryBrush")));

        controls::TextBox source{};
        source.Header(box_value(resources::GetString(L"ScriptSource")));
        source.AcceptsReturn(true);
        source.TextWrapping(xaml::TextWrapping::Wrap);
        source.MinHeight(80);
        source.MaxLength(static_cast<int32_t>(script::CommandScript::MaximumSource));
        source.PlaceholderText(L"midi.print(midi.list().map(c => c.id).join('\\n'));");
        source.IsSpellCheckEnabled(false);
        xaml::Automation::AutomationProperties::SetAutomationId(source, L"script.source");
        controls::Grid::SetRow(source, 1);
        panel.Children().Append(source);

        controls::StackPanel actions{};
        actions.Spacing(6);

        controls::CheckBox edits{};
        edits.Content(box_value(resources::GetString(L"ScriptAllowEdits")));
        edits.IsChecked(false);
        xaml::Automation::AutomationProperties::SetAutomationId(edits, L"script.allowEdits");
        actions.Children().Append(edits);

        controls::StackPanel buttons{};
        buttons.Orientation(controls::Orientation::Horizontal);
        buttons.Spacing(8);

        controls::Button run{};
        run.Content(box_value(resources::GetString(L"ScriptRun")));
        xaml::Automation::AutomationProperties::SetAutomationId(run, L"script.run@pane.script");
        run.Click([weak](auto&&, auto&&) noexcept
            {
                try
                {
                    if (auto const window = weak.get(); window != nullptr && !window->m_closing)
                    {
                        window->RunScript();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to run the script.")
            });
        buttons.Children().Append(run);

        controls::Button stop{};
        stop.Content(box_value(resources::GetString(L"CommandNameStopScript")));
        xaml::Automation::AutomationProperties::SetAutomationId(stop, L"script.stop@pane.script");
        stop.Click([weak](auto&&, auto&&) noexcept
            {
                if (auto const window = weak.get())
                {
                    window->StopScript();
                }
            });
        buttons.Children().Append(stop);

        actions.Children().Append(buttons);
        controls::Grid::SetRow(actions, 2);
        panel.Children().Append(actions);

        controls::TextBox output{};
        output.Header(box_value(resources::GetString(L"ScriptOutput")));
        output.IsReadOnly(true);
        output.AcceptsReturn(true);
        output.TextWrapping(xaml::TextWrapping::Wrap);
        output.MinHeight(64);
        xaml::Automation::AutomationProperties::SetAutomationId(output, L"script.output");
        controls::Grid::SetRow(output, 3);
        panel.Children().Append(output);

        m_scriptPane = panel;
        m_scriptSourceBox = source;
        m_scriptEditChoice = edits;
        m_scriptStartButton = run;
        m_scriptStopButton = stop;
        m_scriptOutputBox = output;

        RefreshScriptPane();
        return m_scriptPane;
    }

    void MainWindow::OpenScriptPane() noexcept
    {
        try
        {
            std::wstring const paneId{ patchbay::ScriptPaneId };

            if (m_closing || m_dockManager == nullptr)
            {
                return;
            }

            ShowDockedPane(paneId);

            if (m_closing || m_dockManager == nullptr || !IsDockedPaneOpen(paneId))
            {
                return;
            }

            m_dockManager->FocusPane(paneId);

            if (m_scriptSourceBox != nullptr && m_scriptRun == nullptr)
            {
                m_scriptSourceBox.Focus(xaml::FocusState::Programmatic);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the script pane.")
    }

    void MainWindow::StopScript() noexcept
    {
        try
        {
            if (m_scriptRun != nullptr)
            {
                m_scriptRun->Cancel();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the script.")
    }

    void MainWindow::RefreshScriptPane() noexcept
    {
        try
        {
            auto const running = m_scriptRun != nullptr;

            if (m_scriptSourceBox != nullptr) { m_scriptSourceBox.IsReadOnly(running); }
            if (m_scriptEditChoice != nullptr) { m_scriptEditChoice.IsEnabled(!running); }
            if (m_scriptStartButton != nullptr) { m_scriptStartButton.IsEnabled(!running && !m_closing); }
            if (m_scriptStopButton != nullptr) { m_scriptStopButton.IsEnabled(running); }

            if (m_scriptOutputBox != nullptr && m_scriptOutputBox.Text() != m_scriptTranscript)
            {
                m_scriptOutputBox.Text(m_scriptTranscript);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the script pane.")
    }

    winrt::fire_and_forget MainWindow::RunScript()
    {
        auto const lifetime = get_strong();

        if (m_closing || m_scriptRun != nullptr || m_scriptSourceBox == nullptr)
        {
            co_return;
        }

        try
        {
            auto const target = AutomationTarget();

            if (target.empty())
            {
                m_scriptTranscript = resources::GetString(L"CommandWhyNotNoPatch");
                RefreshScriptPane();
                co_return;
            }

            auto cleanup = wil::scope_exit([this]() noexcept
                {
                    m_scriptRun.reset();
                    RefreshScriptPane();

                    if (m_refreshMenuBar)
                    {
                        try { m_refreshMenuBar(); }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the menu bar.")
                    }
                });

            // Asked for each run, then cleared, so a script that edits is always chosen on purpose.
            auto const allowEdits = m_scriptEditChoice != nullptr &&
                m_scriptEditChoice.IsChecked() != nullptr && m_scriptEditChoice.IsChecked().Value();
            auto const level = allowEdits ? patchbay::automation::RequestLevel::Edit : patchbay::automation::RequestLevel::View;

            if (m_scriptEditChoice != nullptr)
            {
                m_scriptEditChoice.IsChecked(false);
            }

            auto policy = patchbay::automation::MakeRequestPolicy(level,
                [weak = get_weak()]()
                {
                    auto const window = weak.get();
                    return window != nullptr ? window->AutomationTarget() : std::wstring{};
                },
                [](std::wstring_view id) { return patchbay::AppSettings::Current().CommandPermitted(patchbay::automation::Requester::Script, id); },
                [](std::wstring_view key) { return std::wstring{ resources::GetString(key) }; });

            m_scriptRun = std::make_unique<script::CommandScript>(m_commands, std::move(policy),
                target, std::wstring{ m_scriptSourceBox.Text() });
            m_scriptTranscript = resources::GetString(L"ScriptRunning");
            RefreshScriptPane();

            if (m_refreshMenuBar)
            {
                m_refreshMenuBar();
            }

            script::ScriptState state{};

            do
            {
                co_await NextScriptTurn();

                // The window may have closed, or lost its patch, while the script waited.
                if (m_closing || AutomationTarget() != target)
                {
                    m_scriptRun->Cancel();
                }

                state = m_scriptRun->Advance();
                m_scriptTranscript = m_scriptRun->Output();

                if (state == script::ScriptState::Running)
                {
                    m_scriptTranscript.append(resources::GetString(L"ScriptRunning"));
                    RefreshScriptPane();
                }
            } while (state == script::ScriptState::Running);

            m_scriptTranscript.append(resources::GetString(StatusKey(state)));

            if (!m_scriptRun->Error().empty())
            {
                m_scriptTranscript.append(L"\n").append(m_scriptRun->Error());

                // The library's code for a midi.run without yield in front of it.
                if (std::wstring_view{ m_scriptRun->Error() }.find(L"expectedYield") != std::wstring_view::npos)
                {
                    m_scriptTranscript.append(L"\n").append(resources::GetString(L"ScriptNeedsYield"));
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                m_scriptTranscript = resources::GetString(L"ScriptFailed");
                RefreshScriptPane();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a script failure.")
        }
    }
}
