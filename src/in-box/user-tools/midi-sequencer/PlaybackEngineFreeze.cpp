// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Freeze (design section 72): a generator keeps playing the pass it's on. The pass is pinned the
// first time a render reaches the clip after it was frozen (GeneratorControls.h, FrozenPasses),
// and every render while playing gets the pins. Notes already handed over play out with the ends
// they were handed over with, so freezing or thawing can't leave a note sounding.

#include "PlaybackEngine.h"

namespace midisequencer
{
    _Use_decl_annotations_
    void PlaybackEngine::SetGeneratorFrozen(std::wstring const& clipId, bool frozen)
    {
        std::scoped_lock guard{ m_lock };
        m_frozen.Freeze(clipId, frozen);
    }

    _Use_decl_annotations_
    bool PlaybackEngine::IsGeneratorFrozen(std::wstring const& clipId) const
    {
        std::scoped_lock guard{ m_lock };
        return m_frozen.IsFrozen(clipId);
    }

    _Use_decl_annotations_
    std::optional<uint64_t> PlaybackEngine::FrozenPass(std::wstring const& clipId) const
    {
        std::scoped_lock guard{ m_lock };
        return m_frozen.PinnedPass(clipId);
    }

    void PlaybackEngine::ThawAllGenerators()
    {
        std::scoped_lock guard{ m_lock };
        m_frozen.Clear();
    }
}
