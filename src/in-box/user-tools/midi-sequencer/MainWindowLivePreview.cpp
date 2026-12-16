// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The clip editor's previews while playing (BL05 and BL06, design live-preview-context-proposal.md).
// The As played row, the notes clip outlines and the generator drawings show the pass under the
// playhead as it's heard: playback's heard record says what each stretch was rendered with, and
// the editor reads it without waiting on playback.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "GeneratorListen.h"
#include "SequenceArpeggiator.h"
#include "SequenceMerge.h"

namespace winrt::midisequencer::implementation
{
    void ClipEditorController::UpdateHeardPass() noexcept
    {
        // Left empty when anything fails, so the previews show what they show while stopped.
        std::optional<seq::HeardPass> heard{};
        std::optional<uint64_t> frozen{};
        auto frozenMore = false;

        try
        {
            auto const engine = App().m_engine.get();
            auto const playing = engine != nullptr && engine->IsPlaying();
            auto const clip = playing && !ClipId().empty() ? seq::FindClip(App().m_doc, ClipId()) : nullptr;

            // What was kept from the last frame belongs to this track and this run only.
            if (clip == nullptr || m_heardTrack != TrackId())
            {
                m_heardWatch.Forget();
                m_heardTrack = TrackId();
            }

            if (clip != nullptr)
            {
                auto const where = EditorPlacement();
                auto const length = where.has_value() ? seq::PlacementLength(App().m_doc, *where) : 0;

                if (auto const stretch = m_heardWatch.Update(engine->HeardAt(m_heardTrack)); stretch != nullptr)
                {
                    auto const found = seq::HeardPassOf(*stretch, *clip, where.has_value() ? &*where : nullptr, length, App().m_position);

                    if (found.has_value())
                    {
                        frozen = stretch->Pins.PassOf(seq::HeardClipHash(clip->Id));
                        frozenMore = stretch->Pins.More;
                        heard = found;
                    }
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read what the track is heard playing.")

        if (heard != m_heard || frozen != m_heardFrozen || frozenMore != m_heardFrozenMore)
        {
            m_heard = heard;
            m_heardFrozen = frozen;
            m_heardFrozenMore = frozenMore;
            ++m_heardStamp;
        }
    }

    _Use_decl_annotations_
    seq::LivePlayContext const* ClipEditorController::HeardContext(seq::Clip const& clip, uint64_t pass) const noexcept
    {
        return m_heard.has_value() && m_heard->Pass == pass && clip.Id == ClipId() ? &m_heard->Context : nullptr;
    }

    _Use_decl_annotations_
    bool ClipEditorController::GeneratorInputUnavailable(seq::Clip const& clip) const
    {
        return clip.Generator.has_value() && (seq::ListensEachPass(*clip.Generator) || seq::PlaysHeldKeys(clip)) &&
            App().m_engine != nullptr && App().m_engine->IsPlaying();
    }
}
