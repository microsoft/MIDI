// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The MIDI messages shown under the answers: each panel, the messages for notes and chords, and
// keeping every panel on the format the customer chose.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "CalcMessages.h"
#include "CalcMidi2.h"
#include "CalcPitch.h"

#include <map>
#include "ChordTheory.h"
#include "StringResources.h"

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        // how long Play holds the notes before their Note Offs
        constexpr uint32_t PlayHoldMilliseconds = 1200;

        // Play hands the service what's due this far ahead, checking this often, so the timing
        // stays exact while a stop takes effect within about a tenth of a second.
        constexpr double PlayLookaheadMilliseconds = 100.0;
        constexpr std::chrono::milliseconds PlayCheckInterval{ 25 };
    }
    _Use_decl_annotations_
    std::shared_ptr<ui::MessagePanel> MainWindow::MakeMessagePanel(winrt::hstring const& page, winrt::hstring const& name, MessageBuilder const& build, bool pagePicksDevice)
    {
        auto panel = std::make_shared<ui::MessagePanel>(name, CopyFor(page),
            [weak = get_weak()]()
            {
                if (auto s = weak.get())
                {
                    s->MessageFormatChanged();
                }
            });

        if (build)
        {
            panel->SetPlay([weak = get_weak(), build]()
                {
                    if (auto s = weak.get())
                    {
                        s->Play(build);
                    }
                }, pagePicksDevice ? nullptr : MakeOutputPicker());
        }

        m_messagePanels.push_back(panel);
        return panel;
    }

    _Use_decl_annotations_
    std::shared_ptr<ui::OutputPicker> MainWindow::MakeOutputPicker(bool oneRow)
    {
        auto picker = std::make_shared<ui::OutputPicker>(m_output,
            [weak = get_weak()]()
            {
                if (auto s = weak.get())
                {
                    // the group, channel and velocity are in the messages showing
                    s->MessageFormatChanged();
                }
            }, false, oneRow);

        m_outputPickers.push_back(picker);
        return picker;
    }

    _Use_decl_annotations_
    ui::Card MainWindow::MakeOutputCard(winrt::hstring const& help)
    {
        auto card = ui::MakeCard(res::GetString(L"OutputCardTitle"), L"\uE767");
        card.Body.Children().Append(ui::MakeHelp(help));
        card.Body.Children().Append(MakeOutputPicker(true)->Root());
        return card;
    }

    _Use_decl_annotations_
    void MainWindow::Play(MessageBuilder const& build) noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            // MIDI 1.0 bytes go out as the MIDI 1.0 UMP that carries them
            auto const format = settings.MessageFormat() == ::midicalc::MessageFormat::Midi2
                ? ::midicalc::MessageFormat::Midi2
                : ::midicalc::MessageFormat::Midi1Ump;

            // A new Play ends the one before it, and any chord sounding from being pointed at.
            StopPlayback();
            SoundChord(std::nullopt, 0);

            // each message at its own time, or now, or after the hold when it ends the notes
            std::map<uint32_t, PlaybackStep> times{};

            for (auto const& message : build(format))
            {
                auto const at = message.AtMilliseconds.value_or(message.Release ? PlayHoldMilliseconds : 0u);
                auto& step = times[at];
                step.At = at;
                step.Words.insert(step.Words.end(), message.Words.begin(), message.Words.end());

                if (message.Release)
                {
                    step.Releases.insert(step.Releases.end(), message.Words.begin(), message.Words.end());
                }
            }

            if (times.empty())
            {
                return;
            }

            if (settings.OutputEndpointId().empty())
            {
                ShowStatus(res::GetString(L"PlayErrorNoDevice"));
                return;
            }

            Playback playback{};
            playback.EndpointId = settings.OutputEndpointId();
            playback.EndpointName = settings.OutputEndpointName();
            playback.Start = NextSoundStart();

            for (auto& [at, step] : times)
            {
                playback.Steps.push_back(std::move(step));
            }

            m_playback = std::move(playback);
            SendDuePlayback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play the notes.")
    }

    void MainWindow::SendDuePlayback() noexcept
    {
        try
        {
            if (!m_playback)
            {
                if (m_playbackTimer)
                {
                    m_playbackTimer.Stop();
                }

                return;
            }

            auto& playback = *m_playback;
            auto const now = midi2::MidiClock::Now();
            auto const elapsed = now > playback.Start ? midi2::MidiClock::ConvertTimestampTicksToMilliseconds(now - playback.Start) : 0.0;
            auto const due = elapsed + PlayLookaheadMilliseconds;

            std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule{};

            while (playback.Next < playback.Steps.size() && playback.Steps[playback.Next].At <= due)
            {
                auto& step = playback.Steps[playback.Next++];
                playback.SentThrough = step.At;
                schedule.emplace_back(step.At, std::move(step.Words));
            }

            if (!schedule.empty())
            {
                SendAndReportAsync(playback.EndpointId, playback.EndpointName, std::move(schedule), playback.Start, !playback.Reported);
                playback.Reported = true;
            }

            // Once the service has everything, it ends the notes itself.
            if (playback.Next >= playback.Steps.size())
            {
                m_playback.reset();

                if (m_playbackTimer)
                {
                    m_playbackTimer.Stop();
                }

                return;
            }

            if (!m_playbackTimer && m_dispatcherQueue)
            {
                m_playbackTimer = m_dispatcherQueue.CreateTimer();
                m_playbackTimer.Interval(PlayCheckInterval);
                m_playbackTimer.IsRepeating(true);
                m_playbackTimer.Tick([weak = get_weak()](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->SendDuePlayback();
                        }
                    });
            }

            if (m_playbackTimer && !m_playbackTimer.IsRunning())
            {
                m_playbackTimer.Start();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play the notes.")
    }

    void MainWindow::StopPlayback() noexcept
    {
        try
        {
            if (m_playbackTimer)
            {
                m_playbackTimer.Stop();
            }

            if (!m_playback)
            {
                return;
            }

            auto const playback = std::move(*m_playback);
            m_playback.reset();

            std::vector<uint32_t> releases{};

            for (auto i = playback.Next; i < playback.Steps.size(); ++i)
            {
                auto const& step = playback.Steps[i];
                releases.insert(releases.end(), step.Releases.begin(), step.Releases.end());
            }

            if (releases.empty())
            {
                return;
            }

            // The Note Offs go just after the last notes the service has, which can be a moment
            // ahead of now, so none is left sounding. New sounds start after them.
            auto const at = playback.SentThrough + 1;
            std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule{};
            schedule.emplace_back(at, std::move(releases));
            SendAndReportAsync(playback.EndpointId, playback.EndpointName, std::move(schedule), playback.Start, false);

            m_quietAt = midi2::MidiClock::OffsetTimestampByMilliseconds(playback.Start, static_cast<int64_t>(at) + 1);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop playing.")
    }

    uint64_t MainWindow::NextSoundStart() const noexcept
    {
        auto const now = midi2::MidiClock::Now();
        return m_quietAt > now ? m_quietAt : now;
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::SendAndReportAsync(
        std::wstring endpointId,
        std::wstring endpointName,
        std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule,
        uint64_t start,
        bool report)
    {
        auto lifetime = get_strong();

        try
        {
            auto const problem = co_await m_output->SendScheduleAsync(endpointId, std::move(schedule), start);

            if (!problem.empty())
            {
                // The rest of that Play would fail the same way.
                if (m_playback && m_playback->EndpointId == endpointId)
                {
                    m_playback.reset();
                    SendDuePlayback();
                }

                ShowStatus(res::GetString(std::wstring{ problem }));
                co_return;
            }

            if (report)
            {
                ShowStatus(res::FormatString(L"PlaySent", endpointName));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play the notes.")
    }

    _Use_decl_annotations_
    std::vector<::midicalc::MidiMessage> MainWindow::NoteMessages(std::vector<uint8_t> const& notes, std::optional<::midiapp::ChordSymbol> const& chord, std::optional<::midicalc::MessageFormat> formatOverride)
    {
        auto const& settings = native::AppSettings::Current();
        auto const format = formatOverride.value_or(settings.MessageFormat());
        auto const address = settings.OutputAddress();

        std::vector<::midicalc::MidiMessage> messages{};

        if (chord)
        {
            ::midicalc::MidiMessage name{};
            name.Label = std::wstring{ res::FormatString(L"MessageLabelChordName", ::midiapp::ChordName(*chord, nullptr)) };

            auto const words = ::midiapp::SetChordNameMessage(*chord, nullptr, address.Group, address.Channel);
            name.Words.assign(words.begin(), words.end());
            messages.push_back(std::move(name));
        }

        auto const label = [&](wchar_t const* key, uint8_t note)
            {
                return std::wstring{ res::FormatString(key, ChordNoteName(note, chord), note) };
            };

        for (auto const note : notes)
        {
            messages.push_back(::midicalc::NoteOnMessage(format, address, note, settings.Velocity(), std::nullopt, label(L"MessageLabelNoteOn", note)));
        }

        for (auto const note : notes)
        {
            messages.push_back(::midicalc::NoteOffMessage(format, address, note, label(L"MessageLabelNoteOff", note)));
        }

        return messages;
    }

    _Use_decl_annotations_
    std::vector<::midicalc::MidiMessage> MainWindow::PitchedNoteMessages(uint8_t note, std::optional<double> exactNote, std::optional<::midicalc::MessageFormat> formatOverride)
    {
        auto const& settings = native::AppSettings::Current();
        auto const format = formatOverride.value_or(settings.MessageFormat());
        auto const address = settings.OutputAddress();
        auto const name = ::midicalc::NoteName(note, settings.MiddleCOctave(), false);

        std::optional<uint16_t> pitch{};
        std::wstring onLabel{ res::FormatString(L"MessageLabelNoteOn", name, note) };

        if (exactNote && format == ::midicalc::MessageFormat::Midi2)
        {
            pitch = ::midicalc::Pitch79FromNote(*exactNote);
            onLabel = std::wstring{ res::FormatString(L"MessageLabelNoteOnPitch", name, note, std::format(L"{:04X}", *pitch)) };
        }

        return {
            ::midicalc::NoteOnMessage(format, address, note, settings.Velocity(), pitch, onLabel),
            ::midicalc::NoteOffMessage(format, address, note, std::wstring{ res::FormatString(L"MessageLabelNoteOff", name, note) }) };
    }

    void MainWindow::MessageFormatChanged() noexcept
    {
        try
        {
            m_messagePanels.erase(std::remove_if(m_messagePanels.begin(), m_messagePanels.end(),
                [](auto const& panel) { return panel.expired(); }), m_messagePanels.end());

            for (auto const& weak : m_messagePanels)
            {
                if (auto panel = weak.lock())
                {
                    panel->SyncFormat();
                }
            }

            for (auto const& picker : m_outputPickers)
            {
                picker->Sync();
            }

            UpdateChordToNotes();
            UpdateNamedChord();
            UpdatePitchPage();
            UpdateFifths();
            UpdateFretboard();
            UpdateTab();
        }
        CATCH_LOG()
    }
}
