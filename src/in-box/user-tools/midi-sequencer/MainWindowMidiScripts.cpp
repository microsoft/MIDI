// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "BackgroundWork.h"
#include "MidiScriptText.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        struct ScriptOutput final : midiscript::IStepOutput
        {
            std::function<void(uint32_t const*, uint8_t, uint64_t, seq::ScriptValues const&)> Forward;
            void Deliver(_In_ midiscript::ForwardFrom from, _In_ uint32_t, _In_reads_(count) uint32_t const* words,
                _In_ uint8_t count, _In_ uint64_t time, _In_reads_opt_(n) midiscript::VariableValue const* run, _In_ size_t n) noexcept override
            {
                try
                {
                    seq::ScriptValues values{};
                    if (run && n == values.size()) { std::copy_n(run, n, values.begin()); }
                    // A cleanup note has no input timestamp. Use now for recording and Capture as well as echo.
                    Forward(words, count, from == midiscript::ForwardFrom::Host && !time ? midi2::MidiClock::Now() : time, values);
                }
                CATCH_LOG()
            }
        };

        struct ScriptText final : midiscript::ITextProvider
        {
            std::wstring Text(_In_ midiscript::TextId id) noexcept override
            {
                try
                {
                    return std::wstring{ seq::resources::GetString(std::wstring{ L"MidiScript" }.append(midiscript::TextIdName(id)).c_str()) };
                }
                CATCH_LOG()
                return {};
            }
        };
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncAction MainWindow::CheckScriptDraftAsync(xaml::XamlRoot root, std::wstring name,
        seq::MidiScriptSource source, seq::ScriptPlacement placement)
    {
        namespace res = seq::resources;
        auto strong = get_strong();
        if (m_closing || !root) { co_return; }
        auto doc = m_document.Id();
        auto host = root.Content().as<xaml::FrameworkElement>();
        controls::ContentDialog dialog;
        dialog.XamlRoot(root);
        dialog.RequestedTheme(host.ActualTheme());
        dialog.Title(winrt::box_value(res::FormatString(L"MidiScriptCheckTitle", name)));
        controls::TextBlock code;
        code.Text(winrt::hstring{ source.ReviewText() });
        code.IsTextSelectionEnabled(true);
        code.TextWrapping(xaml::TextWrapping::Wrap);
        controls::TextBlock help;
        help.Text(res::GetString(L"MidiScriptCheckHelp"));
        help.TextWrapping(xaml::TextWrapping::Wrap);
        controls::StackPanel panel;
        panel.Spacing(8);
        panel.Children().Append(help);
        if (source.HasHiddenCharacters())
        {
            controls::TextBlock warning;
            warning.Text(res::GetString(L"MidiScriptHidden"));
            warning.TextWrapping(xaml::TextWrapping::Wrap);
            panel.Children().Append(warning);
        }
        panel.Children().Append(code);
        controls::ScrollViewer scroll;
        scroll.Content(panel);
        dialog.Content(scroll);
        dialog.PrimaryButtonText(res::GetString(L"MidiScriptCheckOnce"));
        dialog.CloseButtonText(res::GetString(L"DialogCancel"));
        dialog.DefaultButton(controls::ContentDialogButton::Close);
        auto unloaded = host.Unloaded(winrt::auto_revoke, [weak = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
        {
            try { if (auto shown = weak.get()) { shown.Hide(); } }
            CATCH_LOG()
        });
        if (!host.IsLoaded()) { co_return; }
        auto answer = co_await dialog.ShowAsync();
        if (m_closing || doc != m_document.Id() || !host.IsLoaded() || answer != controls::ContentDialogResult::Primary) { co_return; }
        std::optional<seq::ScriptCheckResult> result;
        co_await seq::RunOnBackgroundAsync([&]
        {
            ScriptText text;
            result = seq::CheckMidiScript(source, placement, answer == controls::ContentDialogResult::Primary, &text);
        });
        if (m_closing || doc != m_document.Id() || !host.IsLoaded() || !result) { co_return; }
        dialog.Content(winrt::box_value(result->Passed ? res::GetString(L"MidiScriptCheckPassed") :
            res::FormatString(L"MidiScriptCheckFailed", seq::MidiScriptSource::WithVisibleMarkers(result->Error))));
        dialog.PrimaryButtonText(L"");
        dialog.CloseButtonText(res::GetString(L"DialogDone"));
        co_await dialog.ShowAsync();
    }

    _Use_decl_annotations_
    std::shared_ptr<seq::SequencerMidiScript> MainWindow::EnsureMidiScript(seq::ScriptPlacement placement, std::wstring const& id, bool replace, midiscript::OnError onError)
    {
        auto current = m_midiScriptRoutes.load();
        auto const isInput = placement == seq::ScriptPlacement::Input;
        if (current)
        {
            auto const& slots = isInput ? current->Inputs : current->Tracks;
            if (auto slot = slots.find(id); slot != slots.end())
            {
                if (!replace) { return slot->second; }
                slot->second->Stop();
            }
        }
        auto next = current ? std::make_shared<seq::MidiScriptRoutes>(*current) : std::make_shared<seq::MidiScriptRoutes>();
        if (!m_songScriptValues) { m_songScriptValues = std::make_shared<seq::SongScriptValues>(); }
        auto output = std::make_shared<ScriptOutput>();
        output->Forward = [weak = get_weak(), isInput, id](auto words, auto count, auto time, auto const& run)
        {
            if (auto window = weak.get())
            {
                if (isInput) { window->OnInputForward(id, time, words, count, run, true); }
                else { window->OnTrackForward({}, time, words, count, { id, nullptr, true }); }
            }
        };
        auto script = std::make_shared<seq::SequencerMidiScript>(placement, m_songScriptValues, output, onError, std::make_shared<ScriptText>());
        (isInput ? next->Inputs : next->Tracks).insert_or_assign(id, script);
        m_midiScriptRoutes.store(std::move(next));
        return script;
    }

    _Use_decl_annotations_
    void MainWindow::RemoveMidiScript(seq::ScriptPlacement placement, std::wstring const& id)
    {
        auto current = m_midiScriptRoutes.load();
        if (!current) { return; }
        auto const& slots = placement == seq::ScriptPlacement::Input ? current->Inputs : current->Tracks;
        auto slot = slots.find(id);
        if (slot == slots.end()) { return; }
        auto next = std::make_shared<seq::MidiScriptRoutes>(*current);
        (placement == seq::ScriptPlacement::Input ? next->Inputs : next->Tracks).erase(id);
        slot->second->Stop();
        m_midiScriptRoutes.store(next->Inputs.empty() && next->Tracks.empty() ? nullptr : std::move(next));
    }

    void MainWindow::StopSongScripts() noexcept
    {
        if (auto current = m_midiScriptRoutes.load())
        {
            // End input notes through the old track scripts before retiring those scripts too.
            for (auto const& entry : current->Inputs) { entry.second->Stop(); }
            for (auto const& entry : current->Tracks) { entry.second->Stop(); }
            m_midiScriptRoutes.store(nullptr);
        }
        m_songScriptValues.reset();
        m_inputScriptFiles.clear();
        m_trackScriptFiles.clear();
    }

    void MainWindow::ServiceMidiScripts() noexcept
    {
        if (auto current = m_midiScriptRoutes.load())
        {
            for (auto const& entry : current->Inputs) { entry.second->ReloadIfNeeded(); }
            for (auto const& entry : current->Tracks) { entry.second->ReloadIfNeeded(); }
        }
        if (!m_inputScriptFiles.empty() || !m_trackScriptFiles.empty()) { CheckInputScriptsAsync(); }
    }
}
