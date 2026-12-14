// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Detect beat and insert tempo, and Tap tempo (#1379, design section 59).
//
// - Detect beat and insert tempo, in the piano roll's Timing menu: a part played without the
//   metronome is lined up with the song's beats by tempo changes, and its notes move to the new
//   ticks so they still sound when they were played. The math is seq::PlanBeatTempo in
//   BeatDetect.cpp. One undo step, whatever it changes.
// - Tap tempo, the button beside the tempo display, and the T key: the shared midiapp::TapTempo
//   that the MIDI Clock app and the MIDI Multitool use averages the taps. The running tempo shows
//   on the button, and two seconds after the last tap the tempo at the playhead is set, the same
//   tempo typing in the tempo display changes.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "DialogParts.h"
#include "Harmony.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        void Describe(xaml::FrameworkElement const& element, winrt::hstring const& name, winrt::hstring const& tip)
        {
            automation::AutomationProperties::SetName(element, name);
            controls::ToolTipService::SetToolTip(element, winrt::box_value(tip));
        }

        controls::ComboBox Choices(wchar_t const* headerKey, wchar_t const* tipKey, std::initializer_list<wchar_t const*> itemKeys, int32_t selected)
        {
            controls::ComboBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            box.MinWidth(280);
            Describe(box, res::GetString(headerKey), res::GetString(tipKey));

            for (auto const key : itemKeys)
            {
                midiapp::AppendChoice(box.Items(), res::GetString(key));
            }

            box.SelectedIndex(std::clamp(selected, 0, static_cast<int32_t>(itemKeys.size()) - 1));
            return box;
        }

        // Why the beat couldn't be put in, or nothing when it can.
        wchar_t const* ProblemKey(seq::BeatTempoProblem problem) noexcept
        {
            switch (problem)
            {
            case seq::BeatTempoProblem::NotNotes: return L"DetectBeatNotNotes";
            case seq::BeatTempoProblem::Shared: return L"DetectBeatShared";
            case seq::BeatTempoProblem::Loops: return L"DetectBeatLoops";
            case seq::BeatTempoProblem::TooFewNotes: return L"DetectBeatTooFewNotes";
            case seq::BeatTempoProblem::NoBeat: return L"DetectBeatNoBeat";
            default: return nullptr;
            }
        }

        std::wstring Tempo(double beatsPerMinute)
        {
            return std::format(L"{:.1f}", beatsPerMinute);
        }
    }

    // ---------------------------------------------------------------- detect beat and insert tempo

    winrt::fire_and_forget ClipEditorController::ShowDetectBeatAsync()
    {
        auto strong = KeepEditor();

        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());
            auto const where = EditorPlacement();

            if (clip == nullptr || clip->Notes.empty())
            {
                co_return;
            }

            if (!where.has_value())
            {
                App().ShowMessage(res::GetString(L"DetectBeatNeedsTimeline"));
                co_return;
            }

            // Refused before asking anything: there's no one place in time to line up.
            if (seq::CountClipUses(App().m_doc, clip->Id) > 1)
            {
                App().ShowMessage(res::GetString(L"DetectBeatShared"));
                co_return;
            }

            if (clip->Loop && where->Length > clip->Length)
            {
                App().ShowMessage(res::GetString(L"DetectBeatLoops"));
                co_return;
            }

            auto const selected = m_roll.Selection().size();
            auto const total = clip->Notes.size();
            auto settings = App().m_beatTempo;
            settings.StartBeatsPerMinute = seq::TempoMap{ App().m_doc.Tempo }.BeatsPerMinuteAtTick(where->Tick);

            controls::StackPanel panel{};
            panel.Spacing(12);
            panel.MaxWidth(420);
            panel.Children().Append(dialogparts::Note(res::GetString(L"DetectBeatHelp"), App().BrushFor(App().m_palette.Text2)));
            panel.Children().Append(dialogparts::Note(selected > 0
                ? res::FormatString(L"DetectBeatUsesSelectedFormat", selected)
                : res::FormatString(L"DetectBeatUsesAllFormat", total), App().BrushFor(App().m_palette.Text2)));

            auto const beat = Choices(L"DetectBeatBeat", L"DetectBeatBeatTip",
                { L"DetectBeatQuarter", L"DetectBeatEighth", L"DetectBeatHalf" }, static_cast<int32_t>(settings.Beat));
            panel.Children().Append(beat);

            controls::NumberBox tempo{};
            tempo.Header(winrt::box_value(res::GetString(L"DetectBeatTempo")));
            Describe(tempo, res::GetString(L"DetectBeatTempo"), res::GetString(L"DetectBeatTempoTip"));
            tempo.Minimum(seq::MinimumBeatsPerMinute);
            tempo.Maximum(seq::MaximumBeatsPerMinute);
            tempo.SmallChange(1);
            tempo.LargeChange(10);
            tempo.Value(std::round(settings.StartBeatsPerMinute * 10.0) / 10.0);
            tempo.Width(160);
            tempo.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            midiapp::UseTouchSpinButtons(tempo);
            panel.Children().Append(tempo);

            auto const drift = Choices(L"DetectBeatDrift", L"DetectBeatDriftTip",
                { L"DetectBeatDriftSteady", L"DetectBeatDriftSome", L"DetectBeatDriftFree" }, static_cast<int32_t>(settings.Drift));
            panel.Children().Append(drift);

            auto const others = Choices(L"DetectBeatOthers", L"DetectBeatOthersTip",
                { L"DetectBeatOthersOnBeats", L"DetectBeatOthersInTime" }, settings.KeepOthersInRealTime ? 1 : 0);
            panel.Children().Append(others);

            controls::ContentDialog dialog{};
            auto const checkTarget = CheckClipEditorDialog(true);
            dialog.XamlRoot(Widgets().EditorPanel.XamlRoot());
            dialog.Title(winrt::box_value(res::GetString(L"DetectBeatTitle")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"DetectBeatApply"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            if (co_await dialog.ShowAsync() != controls::ContentDialogResult::Primary)
            {
                co_return;
            }

            if (!checkTarget()) { co_return; }
            settings.Beat = static_cast<seq::BeatNote>(std::clamp(beat.SelectedIndex(), 0, 2));
            settings.Drift = static_cast<midiapp::BeatFollow>(std::clamp(drift.SelectedIndex(), 0, 2));
            settings.KeepOthersInRealTime = others.SelectedIndex() == 1;

            if (auto const typed = tempo.Value(); std::isfinite(typed))
            {
                settings.StartBeatsPerMinute = std::clamp(typed, seq::MinimumBeatsPerMinute, seq::MaximumBeatsPerMinute);
            }

            App().m_beatTempo = settings;
            ApplyBeatTempo(settings);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to detect the beat.")
    }

    _Use_decl_annotations_
    void ClipEditorController::ApplyBeatTempo(seq::BeatTempoSettings const& settings) noexcept
    {
        try
        {
            // The clip and its place as they are now, in case they changed while the dialog was open.
            auto const where = EditorPlacement();

            if (seq::FindClip(App().m_doc, ClipId()) == nullptr || !where.has_value())
            {
                return;
            }

            auto edit = seq::PlanBeatTempo(App().m_doc, TrackId(), *where, m_roll.Selection(), settings);

            if (auto const problem = ProblemKey(edit.Problem); problem != nullptr)
            {
                App().ShowMessage(res::GetString(problem));
                return;
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeTempoChange(App().m_doc.Tempo, edit.Tempo));
            App().m_doc.Tempo = std::move(edit.Tempo);

            for (auto& changed : edit.Clips)
            {
                if (auto const existing = seq::FindClip(App().m_doc, changed.Id); existing != nullptr)
                {
                    changes.push_back(seq::MakeWholeClipChange(*existing, changed));
                    *existing = std::move(changed);
                }
            }

            if (edit.Tracks.has_value())
            {
                changes.push_back(seq::MakeTracksChange(App().m_doc.Tracks, *edit.Tracks));
                App().m_doc.Tracks = std::move(*edit.Tracks);
            }

            if (edit.LyricsChanged)
            {
                changes.push_back(seq::MakeLyricsChange(App().m_doc.Lyrics, edit.Lyrics));
                App().m_doc.Lyrics = std::move(edit.Lyrics);
            }

            if (edit.HarmonyChanged)
            {
                changes.push_back(seq::MakeHarmonyChange(App().m_doc.Harmony, edit.Harmony));
                App().m_doc.Harmony = std::move(edit.Harmony);
            }

            if (edit.TagsChanged)
            {
                changes.push_back(seq::MakeSequenceTagsChange(App().m_doc.Tags, edit.Tags));
                App().m_doc.Tags = std::move(edit.Tags);
            }

            m_roll.ClearSelection();
            App().Commit(std::wstring{ res::GetString(L"UndoDetectBeat") }, std::move(changes));

            App().ShowMessage(res::FormatString(L"DetectBeatDoneFormat", edit.Beats, edit.TempoChanges,
                Tempo(edit.SlowestBeatsPerMinute), Tempo(edit.FastestBeatsPerMinute)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to insert the tempo changes.")
    }

    // ---------------------------------------------------------------- tap tempo

    _Use_decl_annotations_
    void MainWindow::OnTapTempoClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"tempo.tapTempo", commandkit::Source::Button);
    }

    seq::CommandResult MainWindow::TapTempoNow() noexcept
    {
        try
        {
            m_tappedTempo = m_tapTempo.Tap();
            auto const text = m_tappedTempo.has_value() ? winrt::hstring{ Tempo(*m_tappedTempo) } : res::GetString(L"TapTempoIdle");

            TapTempoText().Text(text);
            automation::AutomationProperties::SetItemStatus(TapTempoButton(), text);

            // Set a moment after the last tap.
            if (m_tapTempoTimer == nullptr)
            {
                m_tapTempoTimer = DispatcherQueue().CreateTimer();
                m_tapTempoTimer.IsRepeating(false);
                m_tapTempoTimer.Interval(std::chrono::milliseconds{ static_cast<int64_t>(seq::TapTempoSetAfterSeconds * 1000.0) });
                m_tapTempoTimer.Tick([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->FinishTapTempo();
                    }
                });
            }

            m_tapTempoTimer.Stop();
            m_tapTempoTimer.Start();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to tap the tempo.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting the tap tempo timer failed.");
    }

    void MainWindow::FinishTapTempo() noexcept
    {
        try
        {
            auto const tempo = m_tappedTempo;
            auto const ready = m_tapTempo.TapCount() >= seq::TapTempoMinimumTaps && tempo.has_value();
            m_tapTempo.Reset();
            m_tappedTempo.reset();

            TapTempoText().Text(res::GetString(L"TapTempoIdle"));
            automation::AutomationProperties::SetItemStatus(TapTempoButton(), L"");

            if (!ready)
            {
                ShowMessage(res::GetString(L"TapTempoTooFew"));
                return;
            }

            auto& points = m_doc.Tempo;

            if (points.empty())
            {
                return;
            }

            // The tempo in effect at the playhead, which is the song's first tempo when there are
            // no tempo changes: the same one typing in the tempo display changes.
            auto const index = static_cast<size_t>(std::max<ptrdiff_t>(0, std::distance(points.begin(),
                std::upper_bound(points.begin(), points.end(), m_position, [](int64_t value, seq::TempoPoint const& point) { return value < point.Tick; })) - 1));
            auto const value = std::clamp(std::round(*tempo * 100.0) / 100.0, seq::MinimumBeatsPerMinute, seq::MaximumBeatsPerMinute);

            if (std::abs(points[index].BeatsPerMinute - value) >= 0.0001)
            {
                auto before = points;
                points[index].BeatsPerMinute = value;

                seq::ChangeList changes{};
                changes.push_back(seq::MakeTempoChange(std::move(before), points));
                Commit(std::wstring{ res::GetString(L"UndoTapTempo") }, std::move(changes));
            }

            ShowMessage(res::FormatString(L"TapTempoSetFormat", Tempo(value)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set the tapped tempo.")
    }
}
