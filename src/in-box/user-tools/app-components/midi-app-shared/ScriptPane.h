// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "CommandScript.h"
#include "HelpText.h"
#include "MidiAppTelemetry.h"

// The Script pane every tool docks: a script the customer pastes in runs through the same
// commands as the keys and menus, one slice per UI turn, on the window's own document only. The
// tool supplies its strings, what the script acts on, and the rules a request is checked against.
// The tool needs the scripting library (scripting\CommandScript.props) as well as this folder.
namespace midiapp
{
    // Takes an element out of whatever holds it, so it can be docked somewhere else.
    inline void DetachFromParent(_In_ winrt::Microsoft::UI::Xaml::UIElement const& element)
    {
        namespace controls = winrt::Microsoft::UI::Xaml::Controls;

        auto const parent = winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetParent(element);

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

    struct ScriptConsoleHooks
    {
        // The tool's string for a resource key. The pane uses ScriptInstructions, ScriptSource,
        // ScriptAllowEdits, ScriptRun, ScriptOutput, ScriptRunning, ScriptDone, ScriptCanceled,
        // ScriptTimedOut, ScriptTooLarge and ScriptFailed, plus the two keys below.
        std::function<std::wstring(std::wstring_view)> GetString;

        // The Stop button's words.
        std::wstring StopKey;

        // Shown when Target is empty, so there's nothing for a script to act on.
        std::wstring NoTargetKey;

        // Shown under the error when a script calls midi.run without yield. Optional.
        std::wstring NeedsYieldKey;

        // The window, held for the length of a run, or null once it's gone. Must not hold the
        // window itself: capture a weak reference.
        std::function<winrt::Windows::Foundation::IInspectable()> KeepAlive;

        std::function<bool()> Closing;

        // The document a script acts on. A run stops if this changes under it.
        std::function<std::wstring()> Target;

        // The rules each request is checked against, at the edit level or the safe one.
        std::function<commandkit::RequestPolicy(bool allowEdits)> MakePolicy;

        // Called when a run starts or ends, so menus can update. Optional.
        std::function<void()> RunningChanged;
    };

    // Lives in the window, on its UI thread, and must not outlive the command registry.
    class ScriptConsole final
    {
    public:
        ScriptConsole(_Inout_ commandkit::CommandRegistry& registry, _In_ ScriptConsoleHooks hooks) :
            m_registry{ registry }, m_hooks{ std::move(hooks) }
        {
        }

        ScriptConsole(ScriptConsole const&) = delete;
        ScriptConsole& operator=(_In_ ScriptConsole const&) = delete;

        bool Running() const noexcept { return m_run != nullptr; }

        // The pane if it's been built, without building it.
        winrt::Microsoft::UI::Xaml::FrameworkElement BuiltPane() const noexcept { return m_pane; }

        // Built once and kept, so the script and its output survive the pane moving or closing.
        // The help text uses the brush given the first time; pass the tool's secondary text brush
        // if it keeps one in step with the theme, or null for the default color.
        winrt::Microsoft::UI::Xaml::FrameworkElement Pane(
            _In_opt_ winrt::Microsoft::UI::Xaml::Media::Brush const& helpBrush)
        {
            if (m_pane != nullptr)
            {
                DetachFromParent(m_pane);
                return m_pane;
            }

            namespace xaml = winrt::Microsoft::UI::Xaml;
            namespace controls = winrt::Microsoft::UI::Xaml::Controls;
            using xaml::Automation::AutomationProperties;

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

            panel.Children().Append(MakeHelpText(winrt::hstring{ Text(L"ScriptInstructions") }, helpBrush));

            controls::TextBox source{};
            source.Header(winrt::box_value(Text(L"ScriptSource")));
            source.AcceptsReturn(true);
            source.TextWrapping(xaml::TextWrapping::Wrap);
            source.MinHeight(80);
            source.MaxLength(static_cast<int32_t>(midi::scripting::CommandScript::MaximumSource));
            source.PlaceholderText(L"midi.print(midi.list().map(c => c.id).join('\\n'));");
            source.IsSpellCheckEnabled(false);
            AutomationProperties::SetAutomationId(source, L"script.source");
            controls::Grid::SetRow(source, 1);
            panel.Children().Append(source);

            controls::StackPanel actions{};
            actions.Spacing(6);

            controls::CheckBox edits{};
            edits.Content(winrt::box_value(Text(L"ScriptAllowEdits")));
            edits.IsChecked(false);
            AutomationProperties::SetAutomationId(edits, L"script.allowEdits");
            actions.Children().Append(edits);

            controls::StackPanel buttons{};
            buttons.Orientation(controls::Orientation::Horizontal);
            buttons.Spacing(8);

            // The button can outlive the window, so it reaches this console only while the window
            // it lives in is still there.
            controls::Button run{};
            run.Content(winrt::box_value(Text(L"ScriptRun")));
            AutomationProperties::SetAutomationId(run, L"script.run@pane.script");
            run.Click([this, keepAlive = m_hooks.KeepAlive](auto&&, auto&&) noexcept
                {
                    try
                    {
                        if (auto const window = keepAlive())
                        {
                            Run(window);
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to run the script.")
                });
            buttons.Children().Append(run);

            controls::Button stop{};
            stop.Content(winrt::box_value(Text(m_hooks.StopKey)));
            AutomationProperties::SetAutomationId(stop, L"script.stop@pane.script");
            stop.Click([this, keepAlive = m_hooks.KeepAlive](auto&&, auto&&) noexcept
                {
                    try
                    {
                        if (keepAlive() != nullptr)
                        {
                            Stop();
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to stop the script.")
                });
            buttons.Children().Append(stop);

            actions.Children().Append(buttons);
            controls::Grid::SetRow(actions, 2);
            panel.Children().Append(actions);

            controls::TextBox output{};
            output.Header(winrt::box_value(Text(L"ScriptOutput")));
            output.IsReadOnly(true);
            output.AcceptsReturn(true);
            output.TextWrapping(xaml::TextWrapping::Wrap);
            output.MinHeight(64);
            AutomationProperties::SetAutomationId(output, L"script.output");
            controls::Grid::SetRow(output, 3);
            panel.Children().Append(output);

            m_pane = panel;
            m_source = source;
            m_editChoice = edits;
            m_startButton = run;
            m_stopButton = stop;
            m_output = output;

            Refresh();
            return m_pane;
        }

        void FocusSource() noexcept
        {
            try
            {
                if (m_source != nullptr && m_run == nullptr)
                {
                    m_source.Focus(winrt::Microsoft::UI::Xaml::FocusState::Programmatic);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to focus the script.")
        }

        void Stop() noexcept
        {
            try
            {
                if (m_run != nullptr)
                {
                    m_run->Cancel();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to stop the script.")
        }

        void Refresh() noexcept
        {
            try
            {
                auto const running = m_run != nullptr;

                if (m_source != nullptr) { m_source.IsReadOnly(running); }
                if (m_editChoice != nullptr) { m_editChoice.IsEnabled(!running); }
                if (m_startButton != nullptr) { m_startButton.IsEnabled(!running && !Closing()); }
                if (m_stopButton != nullptr) { m_stopButton.IsEnabled(running); }

                if (m_output != nullptr && m_output.Text() != m_transcript)
                {
                    m_output.Text(m_transcript);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the script pane.")
        }

        // Runs the script in the pane. keepAlive is the window, so this console stays valid
        // across the awaits.
        winrt::fire_and_forget Run(_In_ winrt::Windows::Foundation::IInspectable keepAlive)
        {
            namespace script = ::midi::scripting;

            try
            {
                if (keepAlive == nullptr || Closing() || m_run != nullptr || m_source == nullptr)
                {
                    co_return;
                }

                auto const target = m_hooks.Target();

                if (target.empty())
                {
                    m_transcript = Text(m_hooks.NoTargetKey);
                    Refresh();
                    co_return;
                }

                auto cleanup = wil::scope_exit([this]() noexcept
                    {
                        m_run.reset();
                        Refresh();
                        NotifyRunningChanged();
                    });

                // Asked for each run, then cleared, so a script that edits is always chosen on purpose.
                auto const allowEdits = m_editChoice != nullptr &&
                    m_editChoice.IsChecked() != nullptr && m_editChoice.IsChecked().Value();

                if (m_editChoice != nullptr)
                {
                    m_editChoice.IsChecked(false);
                }

                m_run = std::make_unique<script::CommandScript>(m_registry, m_hooks.MakePolicy(allowEdits),
                    target, std::wstring{ m_source.Text() });
                m_transcript = Text(L"ScriptRunning");
                Refresh();
                NotifyRunningChanged();

                script::ScriptState state{};

                do
                {
                    // Only the timer waits elsewhere; this resumes in the window's UI apartment.
                    co_await winrt::resume_after(std::chrono::milliseconds(16));

                    // The window may have closed, or moved to another document, while the script waited.
                    if (Closing() || m_hooks.Target() != target)
                    {
                        m_run->Cancel();
                    }

                    state = m_run->Advance();
                    m_transcript = m_run->Output();

                    if (state == script::ScriptState::Running)
                    {
                        m_transcript.append(Text(L"ScriptRunning"));
                        Refresh();
                    }
                } while (state == script::ScriptState::Running);

                m_transcript.append(Text(StatusKey(state)));

                if (!m_run->Error().empty())
                {
                    m_transcript.append(L"\n").append(m_run->Error());

                    // The library's code for a midi.run without yield in front of it.
                    if (!m_hooks.NeedsYieldKey.empty() &&
                        std::wstring_view{ m_run->Error() }.find(L"expectedYield") != std::wstring_view::npos)
                    {
                        m_transcript.append(L"\n").append(Text(m_hooks.NeedsYieldKey));
                    }
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();

                try
                {
                    m_transcript = Text(L"ScriptFailed");
                    Refresh();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to report a script failure.")
            }
        }

    private:
        static std::wstring_view StatusKey(_In_ midi::scripting::ScriptState state) noexcept
        {
            using midi::scripting::ScriptState;

            switch (state)
            {
            case ScriptState::Done: return L"ScriptDone";
            case ScriptState::Canceled: return L"ScriptCanceled";
            case ScriptState::TimedOut: return L"ScriptTimedOut";
            case ScriptState::TooLarge: return L"ScriptTooLarge";
            default: return L"ScriptFailed";
            }
        }

        std::wstring Text(_In_ std::wstring_view key) const
        {
            return m_hooks.GetString ? m_hooks.GetString(key) : std::wstring{};
        }

        bool Closing() const
        {
            return m_hooks.Closing && m_hooks.Closing();
        }

        void NotifyRunningChanged() noexcept
        {
            try
            {
                if (m_hooks.RunningChanged) { m_hooks.RunningChanged(); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to update for the script starting or stopping.")
        }

        commandkit::CommandRegistry& m_registry;
        ScriptConsoleHooks m_hooks;

        winrt::Microsoft::UI::Xaml::Controls::Grid m_pane{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox m_source{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox m_output{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox m_editChoice{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_startButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_stopButton{ nullptr };

        std::unique_ptr<::midi::scripting::CommandScript> m_run{};
        std::wstring m_transcript{};
    };
}
