// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Chords window's MIDI input (chord-editor-proposal.md, section 2): while it's on and the
// window is open, the keys held on any MIDI source are named. The best name goes in the type box,
// where Enter uses it, and the other names that fit are offered beside what was read. The keys
// still play and record as they always do.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindowChordsParts.h"

#include "Harmony.h"
#include "NoteFieldText.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace chordsparts;

    namespace
    {
        // As many sources as a note field's Listen opens.
        constexpr size_t MaximumChordListenSources = 64;

        // More keys than anyone holds, so a lost note-off can't grow the list for ever.
        constexpr size_t MaximumHeldKeys = 128;

        // The names offered beside the one in the type box.
        constexpr size_t MaximumOffers = 3;

        seq::ChordEvent EventOf(_In_ midiapp::ChordSymbol const& chord)
        {
            seq::ChordEvent event{};
            event.Root = chord.Root;
            event.Type = chord.Type;
            event.Bass = chord.Bass;
            return event;
        }
    }

    void MainWindow::StartChordListen() noexcept
    {
        try
        {
            std::vector<std::wstring> ids{};

            if (m_directory != nullptr)
            {
                for (auto const& endpoint : m_directory->Snapshot())
                {
                    if (endpoint.Live.SourceGroupCount() > 0 && !endpoint.Live.EndpointDeviceId.empty() && ids.size() < MaximumChordListenSources)
                    {
                        ids.push_back(endpoint.Live.EndpointDeviceId);
                    }
                }
            }

            {
                std::scoped_lock guard{ m_inputLock };
                m_chordListenIds = std::move(ids);
                m_chordListenHeld.clear();
                ++m_chordListenToken;
            }

            // The line under the type box says to play, or that there's nothing to listen to.
            ReadChordsTypeBox();
            PrepareConnectionsAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start MIDI input in the Chords window.")
    }

    void MainWindow::StopChordListen() noexcept
    {
        try
        {
            auto listening{ false };

            {
                std::scoped_lock guard{ m_inputLock };
                listening = !m_chordListenIds.empty();
                m_chordListenIds.clear();
                m_chordListenHeld.clear();
                ++m_chordListenToken;
            }

            if (auto const pane = m_chords; pane && pane->Offers)
            {
                pane->Offers.Children().Clear();
                pane->OfferedFor.clear();
            }

            ReadChordsTypeBox();

            if (listening)
            {
                PrepareConnectionsAsync();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop MIDI input in the Chords window.")
    }

    std::vector<std::wstring> MainWindow::ChordListenSources()
    {
        std::scoped_lock guard{ m_inputLock };
        return m_chordListenIds;
    }

    _Use_decl_annotations_
    void MainWindow::HearChordListen(std::wstring const& endpointId, uint32_t const* words, uint8_t wordCount) noexcept
    {
        // On the input thread. Quick, and nothing here touches XAML.
        try
        {
            auto const on = seq::NoteOnIn(words, wordCount);
            auto const off = on ? std::nullopt : seq::NoteOffIn(words, wordCount);

            if (!on && !off)
            {
                return;
            }

            std::vector<uint8_t> held{};
            uint64_t token{ 0 };

            {
                std::scoped_lock guard{ m_inputLock };

                if (m_chordListenIds.empty())
                {
                    return;
                }

                auto const matches = std::any_of(m_chordListenIds.begin(), m_chordListenIds.end(), [&endpointId](std::wstring const& id)
                {
                    try
                    {
                        return midiapp::EndpointIdsMatch(winrt::hstring{ id }, winrt::hstring{ endpointId });
                    }
                    catch (...)
                    {
                        return false;
                    }
                });

                if (!matches)
                {
                    return;
                }

                // Letting go keeps the name that's showing; only a key going down names the keys again.
                if (off)
                {
                    std::erase(m_chordListenHeld, off->Number);
                    return;
                }

                if (std::find(m_chordListenHeld.begin(), m_chordListenHeld.end(), on->Number) == m_chordListenHeld.end() &&
                    m_chordListenHeld.size() < MaximumHeldKeys)
                {
                    m_chordListenHeld.push_back(on->Number);
                }

                held = m_chordListenHeld;
                token = m_chordListenToken;
            }

            if (m_uiQueue != nullptr)
            {
                m_uiQueue.TryEnqueue([weak = get_weak(), token, held = std::move(held)]()
                {
                    if (auto s = weak.get())
                    {
                        s->ChordListenHeard(token, held);
                    }
                });
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MainWindow::ChordListenHeard(uint64_t token, std::vector<uint8_t> const& keys) noexcept
    {
        try
        {
            {
                std::scoped_lock guard{ m_inputLock };

                if (token != m_chordListenToken)
                {
                    return;
                }
            }

            auto const pane = m_chords;

            if (m_closing || !pane || !pane->TypeBox || !pane->Offers || !pane->MidiInputOn || keys.empty())
            {
                return;
            }

            auto const key = ChordsPaneKey();
            auto const songKey = key ? &*key : nullptr;
            auto const chords = midiapp::NameChords(keys);
            std::wstring name{};

            if (!chords.empty())
            {
                name = seq::ChordName(EventOf(chords.front()), songKey);
            }
            else if (std::all_of(keys.begin(), keys.end(), [first = keys.front() % 12](uint8_t note) { return note % 12 == first; }))
            {
                // One note, in any octave: its name, which reads as its major chord.
                name = seq::SpellPitchClass(static_cast<uint8_t>(keys.front() % 12), songKey);
            }

            pane->Offers.Children().Clear();
            pane->OfferedFor.clear();

            if (name.empty())
            {
                pane->ReadingIcon.Glyph(L"\uE7BA");
                pane->ReadingIcon.Foreground(media::SolidColorBrush{ m_palette.Caution });
                SetText(pane->Reading, res::GetString(L"ChordsMidiInputUnknown"));
                return;
            }

            // The other names that fit, each a link that uses it.
            for (size_t i = 1; i < chords.size() && i <= MaximumOffers; ++i)
            {
                auto const offered = seq::ChordName(EventOf(chords[i]), songKey);

                controls::HyperlinkButton offer{};
                offer.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                offer.MinHeight(0);
                offer.FontSize(11);
                offer.VerticalAlignment(xaml::VerticalAlignment::Center);
                offer.Content(winrt::box_value(res::FormatString(L"ChordsUseFormat", offered)));
                automation::AutomationProperties::SetName(offer, res::FormatString(L"ChordsUseFormat", offered));
                offer.Click([handler = ChordsHandler([chord = chords[i]](MainWindow& window)
                {
                    if (auto const now = window.ChordsPaneChord())
                    {
                        auto use = *now;
                        use.Root = chord.Root;
                        use.Type = chord.Type;
                        use.Bass = chord.Bass;
                        window.m_chords->Offers.Children().Clear();
                        window.m_chords->OfferedFor.clear();
                        window.UseChordFromPane(use);
                    }
                })](auto&&, auto&&) { handler(); });
                pane->Offers.Children().Append(offer);
            }

            pane->OfferedFor = name;
            pane->TypeBox.Text(winrt::hstring{ name });
            pane->TypeBox.SelectAll();

            // Read now too: the same text again raises no TextChanged, and the line may be saying
            // the keys before couldn't be named.
            ReadChordsTypeBox();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to name the chord played in the Chords window.")
    }
}
