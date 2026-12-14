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
    }
    _Use_decl_annotations_
    std::shared_ptr<ui::MessagePanel> MainWindow::MakeMessagePanel(winrt::hstring const& page, winrt::hstring const& name, MessageBuilder const& build)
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
                }, MakeOutputPicker());
        }

        m_messagePanels.push_back(panel);
        return panel;
    }

    std::shared_ptr<ui::OutputPicker> MainWindow::MakeOutputPicker()
    {
        auto picker = std::make_shared<ui::OutputPicker>(m_output,
            [weak = get_weak()]()
            {
                if (auto s = weak.get())
                {
                    // the group, channel and velocity are in the messages showing
                    s->MessageFormatChanged();
                }
            });

        m_outputPickers.push_back(picker);
        return picker;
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

            // each message at its own time, or now, or after the hold when it ends the notes
            std::map<uint32_t, std::vector<uint32_t>> times{};

            for (auto const& message : build(format))
            {
                auto const at = message.AtMilliseconds.value_or(message.Release ? PlayHoldMilliseconds : 0u);
                auto& into = times[at];
                into.insert(into.end(), message.Words.begin(), message.Words.end());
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

            std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule(times.begin(), times.end());

            SendAndReportAsync(settings.OutputEndpointId(), settings.OutputEndpointName(), std::move(schedule));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play the notes.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::SendAndReportAsync(
        std::wstring endpointId,
        std::wstring endpointName,
        std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule)
    {
        auto lifetime = get_strong();

        try
        {
            auto const problem = co_await m_output->SendScheduleAsync(std::move(endpointId), std::move(schedule));

            if (!problem.empty())
            {
                ShowStatus(res::GetString(std::wstring{ problem }));
                co_return;
            }

            ShowStatus(res::FormatString(L"PlaySent", endpointName));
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
