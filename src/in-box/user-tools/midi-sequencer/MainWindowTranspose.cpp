// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Live transpose (design section 66): the button by the transport and its menu, a track's T, and
// what the headers say while the music is moved. The engine does the moving (PlaybackEngine's
// SetTransposeAmount); LiveTranspose.h has the arithmetic.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "LiveTranspose.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::OnLiveTransposeClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const checked = LiveTransposeToggle().IsChecked();
            SetLiveTransposeOn(checked != nullptr && checked.GetBoolean());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn live transpose on or off.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLiveTransposeMenuClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            ShowLiveTransposeMenu();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the live transpose menu.")
    }

    _Use_decl_annotations_
    void MainWindow::SetLiveTransposeOn(bool on) noexcept
    {
        try
        {
            if (m_doc.LiveTranspose != on)
            {
                // Kept in the file so the sequence opens the way it was left, but not an edit to
                // undo, like a row's height.
                m_doc.LiveTranspose = on;
                m_dirty = true;
                ++m_version;

                Publish();
                UpdateTitle();
                UpdateSavedState();

                if (m_autosaveTimer != nullptr && !m_path.empty() && !m_readOnly)
                {
                    m_autosaveTimer.Stop();
                    m_autosaveTimer.Start();
                }

                // The T tooltips and the Key and chords row say the amount only while it moves notes.
                RebuildHeaders();
            }

            UpdateLiveTransposeButton();
            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn live transpose on or off.")
    }

    _Use_decl_annotations_
    void MainWindow::SetTrackTranspose(std::wstring const& trackId, bool on) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder || track->Transpose == on)
            {
                RebuildHeaders();
                return;
            }

            EditTracks(std::wstring{ res::GetString(on ? L"UndoLiveTransposeOn" : L"UndoLiveTransposeOff") }, [&](seq::Sequence& doc)
            {
                if (auto changed = seq::FindTrack(doc, trackId); changed != nullptr && !changed->IsFolder)
                {
                    changed->Transpose = on;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change a track's live transpose.")
    }

    void MainWindow::BackToNoTranspose() noexcept
    {
        try
        {
            if (m_engine != nullptr)
            {
                m_engine->SetTransposeAmount(0, 0, true);
            }

            UpdateLiveTransposeButton();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to go back to no transpose.")
    }

    _Use_decl_annotations_
    void MainWindow::SetTransposeTakesEffect(seq::TransposeTakesEffect when) noexcept
    {
        try
        {
            // The PC's setting, shared with Set transpose source.
            auto& settings = seq::AppSettings::Current();
            auto source = settings.TransposeSource();
            source.Playing.TakesEffect = when;
            settings.TransposeSource(source);

            if (m_engine != nullptr)
            {
                m_engine->SetTransposeSettings(source.Playing);
            }

            UpdateTransposeRoute();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change when a transpose key takes effect.")
    }

    _Use_decl_annotations_
    void MainWindow::SetTransposeMode(seq::TransposeMode mode) noexcept
    {
        try
        {
            // The PC's setting, shared with Set transpose source.
            auto& settings = seq::AppSettings::Current();
            auto source = settings.TransposeSource();
            source.Playing.Mode = mode;
            settings.TransposeSource(source);

            if (m_engine != nullptr)
            {
                m_engine->SetTransposeSettings(source.Playing);
            }

            UpdateLiveTransposeButton();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change how live transpose moves the music.")
    }

    bool MainWindow::TransposesByScaleSteps() const
    {
        return seq::AppSettings::Current().TransposeSource().Playing.Mode == seq::TransposeMode::ScaleSteps;
    }

    _Use_decl_annotations_
    std::wstring MainWindow::LiveTransposeAmountLabel(int32_t amount, bool steps)
    {
        auto const text = seq::TransposeAmountText(amount);

        if (!steps)
        {
            return text;
        }

        return std::wstring{ res::FormatString(amount == 1 || amount == -1 ? L"LiveTransposeOneStepFormat" : L"LiveTransposeStepsFormat", text) };
    }

    _Use_decl_annotations_
    std::wstring MainWindow::LiveTransposeAmountNow(int32_t amount) const
    {
        if (!TransposesByScaleSteps())
        {
            return LiveTransposeAmountLabel(amount, false);
        }

        // Counted in the scale at the playhead, as the next notes will be.
        auto const tick = m_engine != nullptr && m_engine->IsPlaying() ? m_engine->PositionTick() : m_position;
        auto const scale = seq::TransposeScaleAt(m_doc, tick);
        return LiveTransposeAmountLabel(seq::TransposeStepsForAmount(scale, seq::AppSettings::Current().TransposeSource().Playing.NoTransposeKey, amount), true);
    }

    void MainWindow::ShowLiveTransposeMenu()
    {
        auto const anchor = LiveTransposeMenuButton();
        auto const root = anchor ? anchor.XamlRoot() : nullptr;
        auto context = ReadApplicationCommandContext(root);
        context.Document = seq::NoDocument;
        controls::MenuFlyout menu{};
        auto weak = get_weak();

        controls::MenuFlyoutItem source{};
        source.Text(res::GetString(L"MenuSetTransposeSource"));
        source.Click([weak, root, context](auto&&, auto&&) noexcept
        {
            try
            {
                if (auto s = weak.get())
                {
                    s->ShowSetTransposeSource(root, context, false, seq::CommandCompletion{ [weak](seq::CommandResult result) noexcept
                    {
                        try
                        {
                            if (auto window = weak.get()) { window->ReportShellDialogResult(result); }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to report a Set transpose source result.")
                    } });
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show Set transpose source.")
        });
        menu.Items().Append(source);

        controls::MenuFlyoutItem none{};
        none.Text(res::GetString(L"MenuBackToNoTranspose"));
        none.IsEnabled(m_engine != nullptr && m_engine->TransposeAmount() != 0);
        none.Click([weak](auto&&, auto&&) { if (auto s = weak.get()) { s->BackToNoTranspose(); } });
        menu.Items().Append(none);

        // Chords from the keyboard (design section 69): the way back after Stays.
        auto const liveChord = m_engine != nullptr && m_engine->LiveChord().has_value();

        if (liveChord || seq::AppSettings::Current().TransposeSource().KeysDo == seq::TransposeKeysDo::Chords)
        {
            controls::MenuFlyoutItem row{};
            row.Text(res::GetString(L"MenuBackToRowChords"));
            row.IsEnabled(liveChord);
            row.Click([weak](auto&&, auto&&) { if (auto s = weak.get()) { s->BackToRowChords(); } });
            menu.Items().Append(row);
        }

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        controls::MenuFlyoutSubItem when{};
        when.Text(res::GetString(L"MenuTransposeTakesEffect"));

        std::array<std::pair<seq::TransposeTakesEffect, wchar_t const*>, 3> const choices{ {
            { seq::TransposeTakesEffect::RightAway, L"MenuTransposeRightAway" },
            { seq::TransposeTakesEffect::NextBeat, L"MenuTransposeNextBeat" },
            { seq::TransposeTakesEffect::NextBar, L"MenuTransposeNextBar" },
        } };

        for (auto const& [choice, key] : choices)
        {
            controls::RadioMenuFlyoutItem item{};
            item.Text(res::GetString(key));
            item.GroupName(L"TransposeTakesEffect");
            item.IsChecked(seq::AppSettings::Current().TransposeSource().Playing.TakesEffect == choice);
            item.Click([weak, choice](auto&&, auto&&) { if (auto s = weak.get()) { s->SetTransposeTakesEffect(choice); } });
            when.Items().Append(item);
        }

        menu.Items().Append(when);

        // Semitones, or steps of the song's scale (design section 70).
        controls::MenuFlyoutSubItem moveBy{};
        moveBy.Text(res::GetString(L"MenuTransposeMoveBy"));

        std::array<std::pair<seq::TransposeMode, wchar_t const*>, 2> const modes{ {
            { seq::TransposeMode::Semitones, L"MenuTransposeBySemitones" },
            { seq::TransposeMode::ScaleSteps, L"MenuTransposeByScaleSteps" },
        } };

        for (auto const& [mode, key] : modes)
        {
            controls::RadioMenuFlyoutItem item{};
            item.Text(res::GetString(key));
            item.GroupName(L"TransposeMode");
            item.IsChecked(seq::AppSettings::Current().TransposeSource().Playing.Mode == mode);
            item.Click([weak, mode](auto&&, auto&&) { if (auto s = weak.get()) { s->SetTransposeMode(mode); } });
            moveBy.Items().Append(item);
        }

        menu.Items().Append(moveBy);
        menu.ShowAt(anchor);
    }

    void MainWindow::UpdateLiveTransposeButton() noexcept
    {
        try
        {
            auto const playing = m_engine != nullptr && m_engine->IsPlaying();
            auto const amount = m_engine != nullptr ? m_engine->TransposeAmount() : 0;

            LiveTransposeToggle().IsChecked(m_doc.LiveTranspose);
            auto const text = LiveTransposeAmountNow(amount);
            LiveTransposeAmountText().Text(winrt::hstring{ text });

            // While stopped, an amount waiting for Play is shown dimmed.
            LiveTransposeAmountText().Opacity(!playing && amount != 0 ? 0.55 : 1.0);

            // A chord from the keyboard shows on the Key and chords row header.
            UpdateLiveChordShown();

            // And both show in the stage view.
            UpdateStageView();

            if (amount == m_shownTransposeAmount && playing == m_shownTransposePlaying && text == m_shownTransposeText)
            {
                return;
            }

            // The headers say the amount only while it moves notes: rebuilt when that changes.
            // By scale steps, the same key can read as a different number of steps after a key
            // change.
            auto const wasMoving = m_shownTransposePlaying && m_shownTransposeAmount != 0;
            m_shownTransposeAmount = amount;
            m_shownTransposePlaying = playing;
            m_shownTransposeText = text;

            if (wasMoving || (playing && amount != 0))
            {
                RebuildHeaders();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the live transpose amount.")
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::TransposeFlagName(seq::Track const& track) const
    {
        if (m_shownTransposePlaying && m_shownTransposeAmount != 0 && m_doc.LiveTranspose && track.Transpose)
        {
            return res::FormatString(L"LiveTransposeTrackAmountFormat", track.Name, m_shownTransposeText);
        }

        return res::FormatString(L"LiveTransposeTrackFormat", track.Name);
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::HarmonyHeaderKeyText(seq::KeyChange const& key)
    {
        if (m_shownTransposePlaying && m_shownTransposeAmount != 0 && m_doc.LiveTranspose)
        {
            // By scale steps the music stays in the written key.
            auto const playingIn = TransposesByScaleSteps() ? key : seq::TransposedKey(key, m_shownTransposeAmount);
            return res::FormatString(L"KeyAndChordsPlayingInFormat", KeyDisplayName(playingIn), m_shownTransposeText);
        }

        return KeyDisplayName(key);
    }
}
