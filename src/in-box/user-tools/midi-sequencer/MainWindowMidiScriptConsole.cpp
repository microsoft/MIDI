// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    namespace res = ::midisequencer::resources;

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ShowMidiScriptConsoleAsync(xaml::XamlRoot root)
    {
        auto strong = get_strong();
        if (m_choosingInputScript || m_closing || !root) { co_return; }
        m_choosingInputScript = true;
        auto done = wil::scope_exit([&] { m_choosingInputScript = false; });
        try
        {
            controls::ComboBox choices;
            choices.Header(winrt::box_value(res::GetString(L"MidiScriptConsoleSource")));
            choices.DisplayMemberPath(L"DisplayName");
            std::vector<std::weak_ptr<seq::SequencerMidiScript>> scripts;
            if (auto routes = m_midiScriptRoutes.load())
            {
                for (auto const& [id, script] : routes->Inputs)
                {
                    if (auto local = m_inputScriptFiles.find(id); local != m_inputScriptFiles.end())
                    {
                        midiapp::AppendChoice(choices.Items(), res::FormatString(L"InputScriptReviewFile", local->second.Assignment.File, local->second.Device));
                        scripts.emplace_back(script);
                    }
                }
                for (auto const& [id, script] : routes->Tracks)
                {
                    if (auto track = seq::FindTrack(m_doc, id))
                    {
                        midiapp::AppendChoice(choices.Items(), res::FormatString(L"MidiScriptConsoleTrack", track->Name));
                        scripts.emplace_back(script);
                    }
                }
            }
            choices.SelectedIndex(scripts.empty() ? -1 : 0);
            controls::TextBlock status;
            status.TextWrapping(xaml::TextWrapping::Wrap);
            controls::TextBox output;
            output.Header(winrt::box_value(res::GetString(L"MidiScriptConsoleMessages")));
            output.IsReadOnly(true);
            output.AcceptsReturn(true);
            output.TextWrapping(xaml::TextWrapping::Wrap);
            output.MinHeight(120);
            output.MaxHeight(340);
            auto refresh = [scripts = std::move(scripts), output, status](controls::ComboBox const& box)
            {
                auto index = box.SelectedIndex();
                auto script = index >= 0 && static_cast<size_t>(index) < scripts.size() ? scripts[index].lock() : nullptr;
                if (!script)
                {
                    status.Text(res::GetString(L"MidiScriptConsoleInactive"));
                    output.Text(L"");
                    return;
                }
                auto const counts = script->Counters();
                auto const state = script->State();
                auto key = state == midiscript::StepState::Running ? L"MidiScriptConsoleRunning" :
                    state == midiscript::StepState::TurnedOff ? L"MidiScriptConsoleBreaker" :
                    state == midiscript::StepState::LoadFailed ? L"MidiScriptConsoleFailed" :
                    state == midiscript::StepState::Loading ? L"MidiScriptConsoleLoading" : L"MidiScriptConsoleStopped";
                std::wstring summary{ res::GetString(key) };
                summary += L"\n";
                summary += res::FormatString(L"MidiScriptConsoleCounts", counts.Errors, counts.Slow, counts.Refused, counts.Ignored, counts.ConsoleDropped);
                auto const last = script->LastError();
                if (!last.empty()) { summary += L"\n" + seq::MidiScriptSource::WithVisibleMarkers(last); }
                status.Text(winrt::hstring{ summary });
                std::wstring text;
                for (auto const& line : script->RecentConsole())
                {
                    auto level = line.Level == midiscript::ConsoleLevel::Warning ? L"MidiScriptConsoleWarn" :
                        line.Level == midiscript::ConsoleLevel::Error ? L"MidiScriptConsoleError" : L"MidiScriptConsoleLog";
                    text += res::FormatString(L"MidiScriptConsoleLine", line.TimeMicroseconds, res::GetString(level), seq::MidiScriptSource::WithVisibleMarkers(line.Text));
                    text += L"\r\n";
                }
                output.Text(winrt::hstring{ text });
            };
            refresh(choices);
            choices.SelectionChanged([refresh](auto const& sender, auto&&)
            {
                try { refresh(sender.template as<controls::ComboBox>()); }
                CATCH_LOG()
            });
            controls::Button update;
            update.Content(winrt::box_value(res::GetString(L"MidiScriptConsoleRefresh")));
            update.Click([refresh, choices](auto&&, auto&&)
            {
                try { refresh(choices); }
                CATCH_LOG()
            });
            controls::StackPanel panel;
            panel.Spacing(8);
            for (auto const& item : std::initializer_list<xaml::UIElement>{ choices, status, output, update }) { panel.Children().Append(item); }
            controls::ContentDialog dialog;
            auto host = root.Content().as<xaml::FrameworkElement>();
            dialog.XamlRoot(root);
            dialog.RequestedTheme(host.ActualTheme());
            dialog.Title(winrt::box_value(res::GetString(L"MidiScriptOpenConsole")));
            dialog.Content(panel);
            dialog.CloseButtonText(res::GetString(L"DialogDone"));
            auto unloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
            {
                try { if (auto shown = weakDialog.get()) { shown.Hide(); } }
                CATCH_LOG()
            });
            co_await dialog.ShowAsync();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (!m_closing) { ShowMessage(res::GetString(L"MidiScriptReviewUnavailable")); }
        }
    }
}
