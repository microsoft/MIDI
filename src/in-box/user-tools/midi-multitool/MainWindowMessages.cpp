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
#include "ChordTheory.h"
#include "StringResources.h"

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;

namespace winrt::midimultitool::implementation
{
    _Use_decl_annotations_
    std::shared_ptr<ui::MessagePanel> MainWindow::MakeMessagePanel(winrt::hstring const& page, winrt::hstring const& name)
    {
        auto panel = std::make_shared<ui::MessagePanel>(name, CopyFor(page),
            [weak = get_weak()]()
            {
                if (auto s = weak.get())
                {
                    s->MessageFormatChanged();
                }
            });

        m_messagePanels.push_back(panel);
        return panel;
    }

    _Use_decl_annotations_
    std::vector<::midicalc::MidiMessage> MainWindow::NoteMessages(std::vector<uint8_t> const& notes, std::optional<::midiapp::ChordSymbol> const& chord)
    {
        auto const& settings = native::AppSettings::Current();
        auto const format = settings.MessageFormat();
        auto const address = settings.OutputAddress();
        auto const middleC = settings.MiddleCOctave();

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
                return std::wstring{ res::FormatString(key, ::midicalc::NoteName(note, middleC, false), note) };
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
    std::vector<::midicalc::MidiMessage> MainWindow::PitchedNoteMessages(uint8_t note, std::optional<double> exactNote)
    {
        auto const& settings = native::AppSettings::Current();
        auto const format = settings.MessageFormat();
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

            UpdateChordToNotes();
            UpdateNamedChord();
            UpdatePitchPage();
        }
        CATCH_LOG()
    }
}
