// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "Midi2ProtocolUpgrade.h"
#include "UmpProtocolTranslation.h"

namespace midisequencer
{
    // The translation lives in midi-app-shared, so the Windows MIDI Multitool's Translation page
    // upgrades the same way. This only moves clip events in and out of it.
    struct Midi2ProtocolUpgrade::State
    {
        midiapp::Midi2ProtocolUpgrade Shared{};
    };

    Midi2ProtocolUpgrade::Midi2ProtocolUpgrade() :
        m_state{ std::make_unique<State>() }
    {
    }

    Midi2ProtocolUpgrade::~Midi2ProtocolUpgrade() = default;

    _Use_decl_annotations_
    void Midi2ProtocolUpgrade::Upgrade(std::vector<ClipEvent>& events)
    {
        std::vector<midiapp::TimedUmp> timed{};
        timed.reserve(events.size());

        for (auto const& event : events)
        {
            timed.push_back({ event.Tick, event.Words, event.WordCount });
        }

        m_state->Shared.Upgrade(timed);

        events.clear();
        events.reserve(timed.size());

        for (auto const& event : timed)
        {
            events.push_back({ event.Tick, event.Words, event.WordCount });
        }
    }
}