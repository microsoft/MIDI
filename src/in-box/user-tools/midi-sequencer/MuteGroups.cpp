// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MuteGroups.h"

#include <unordered_set>

namespace midisequencer
{
    namespace
    {
        void MuteOthersInGroup(_Inout_ std::vector<Track>& tracks, _In_ std::wstring_view trackId, _In_ uint8_t group)
        {
            for (auto& track : tracks)
            {
                if (track.Id != trackId && track.MuteGroup == group)
                {
                    track.Muted = true;
                }

                MuteOthersInGroup(track.Children, trackId, group);
            }
        }

        uint8_t Bit(_In_ MomentarySource source) noexcept
        {
            return static_cast<uint8_t>(1u << static_cast<uint8_t>(source));
        }
    }

    _Use_decl_annotations_
    std::wstring MuteGroupLetter(uint8_t group)
    {
        if (group == 0 || group > MuteGroupCount)
        {
            return {};
        }

        return std::wstring(1, static_cast<wchar_t>(L'A' + group - 1));
    }

    _Use_decl_annotations_
    uint8_t MuteGroupFromLetter(std::wstring_view letter) noexcept
    {
        if (letter.size() != 1)
        {
            return 0;
        }

        auto const c = letter[0];

        if (c >= L'A' && c < L'A' + MuteGroupCount)
        {
            return static_cast<uint8_t>(c - L'A' + 1);
        }

        if (c >= L'a' && c < L'a' + MuteGroupCount)
        {
            return static_cast<uint8_t>(c - L'a' + 1);
        }

        return 0;
    }

    _Use_decl_annotations_
    bool SetTrackMuted(Sequence& sequence, std::wstring_view trackId, bool muted)
    {
        auto const track = FindTrack(sequence, trackId);

        if (track == nullptr)
        {
            return false;
        }

        track->Muted = muted;

        if (!muted && track->MuteGroup != 0)
        {
            MuteOthersInGroup(sequence.Tracks, trackId, track->MuteGroup);
        }

        return true;
    }

    _Use_decl_annotations_
    bool HeldSwitches::Press(std::wstring const& trackId, MomentarySource source)
    {
        auto& bits = m_held[trackId];
        auto const was = bits != 0;
        bits = static_cast<uint8_t>(bits | Bit(source));
        return !was;
    }

    _Use_decl_annotations_
    bool HeldSwitches::Release(std::wstring const& trackId, MomentarySource source)
    {
        auto const found = m_held.find(trackId);

        if (found == m_held.end())
        {
            return false;
        }

        found->second = static_cast<uint8_t>(found->second & ~Bit(source));

        if (found->second != 0)
        {
            return false;
        }

        m_held.erase(found);
        return true;
    }

    _Use_decl_annotations_
    bool HeldSwitches::ReleaseAll(MomentarySource source)
    {
        auto const before = m_held.size();

        for (auto& [id, bits] : m_held)
        {
            bits = static_cast<uint8_t>(bits & ~Bit(source));
        }

        std::erase_if(m_held, [](auto const& entry) { return entry.second == 0; });
        return m_held.size() != before;
    }

    _Use_decl_annotations_
    bool HeldSwitches::IsHeld(std::wstring const& trackId) const
    {
        return m_held.contains(trackId);
    }

    _Use_decl_annotations_
    bool HeldSwitches::IsHeldBy(std::wstring const& trackId, MomentarySource source) const
    {
        auto const found = m_held.find(trackId);
        return found != m_held.end() && (found->second & Bit(source)) != 0;
    }

    bool HeldSwitches::Empty() const noexcept
    {
        return m_held.empty();
    }

    _Use_decl_annotations_
    std::unordered_map<std::wstring, MuteSoloShown> HeldMuteSolo(Sequence const& sequence, HeldSwitches const& mutes, HeldSwitches const& solos)
    {
        std::unordered_map<std::wstring, MuteSoloShown> changes{};

        if (mutes.Empty() && solos.Empty())
        {
            return changes;
        }

        std::unordered_map<std::wstring, MuteSoloShown> shown{};
        std::unordered_set<uint8_t> groupsLetThrough{};
        std::unordered_map<uint8_t, std::vector<std::wstring>> groups{};

        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            MuteSoloShown now{ track.Muted, track.Soloed };

            if (mutes.IsHeld(track.Id))
            {
                now.Muted = !track.Muted;

                if (!now.Muted && track.MuteGroup != 0)
                {
                    groupsLetThrough.insert(track.MuteGroup);
                }
            }

            if (solos.IsHeld(track.Id))
            {
                now.Soloed = !track.Soloed;
            }

            if (track.MuteGroup != 0 && !mutes.IsHeld(track.Id))
            {
                groups[track.MuteGroup].push_back(track.Id);
            }

            if (now.Muted != track.Muted || now.Soloed != track.Soloed)
            {
                changes[track.Id] = now;
            }

            shown[track.Id] = now;
            return true;
        });

        // The rest of a group a held mute lets through is quiet while it's held.
        for (auto const group : groupsLetThrough)
        {
            for (auto const& id : groups[group])
            {
                auto& now = shown[id];

                if (!now.Muted)
                {
                    now.Muted = true;
                    changes[id] = now;
                }
            }
        }

        return changes;
    }

    _Use_decl_annotations_
    void ApplyMuteSolo(std::vector<Track>& tracks, std::unordered_map<std::wstring, MuteSoloShown> const& changes)
    {
        if (changes.empty())
        {
            return;
        }

        for (auto& track : tracks)
        {
            if (auto const found = changes.find(track.Id); found != changes.end())
            {
                track.Muted = found->second.Muted;
                track.Soloed = found->second.Soloed;
            }

            ApplyMuteSolo(track.Children, changes);
        }
    }

    _Use_decl_annotations_
    void MomentaryPress::Press(uint64_t nowMilliseconds) noexcept
    {
        m_down = true;
        m_held = false;
        m_pressedAt = nowMilliseconds;
    }

    _Use_decl_annotations_
    bool MomentaryPress::HoldIfDue(uint64_t nowMilliseconds) noexcept
    {
        if (!m_down || m_held || MillisecondsUntilHold(nowMilliseconds) > 0)
        {
            return false;
        }

        m_held = true;
        return true;
    }

    _Use_decl_annotations_
    uint64_t MomentaryPress::MillisecondsUntilHold(uint64_t nowMilliseconds) const noexcept
    {
        if (!m_down || m_held)
        {
            return 0;
        }

        if (nowMilliseconds < m_pressedAt)
        {
            return MomentaryHoldMilliseconds;
        }

        auto const elapsed = nowMilliseconds - m_pressedAt;
        return elapsed >= MomentaryHoldMilliseconds ? 0 : MomentaryHoldMilliseconds - elapsed;
    }

    PressEnd MomentaryPress::Release() noexcept
    {
        if (!m_down)
        {
            return PressEnd::Nothing;
        }

        auto const held = m_held;
        m_down = false;
        m_held = false;
        return held ? PressEnd::LetGo : PressEnd::Click;
    }

    PressEnd MomentaryPress::Cancel() noexcept
    {
        if (!m_down)
        {
            return PressEnd::Nothing;
        }

        auto const held = m_held;
        m_down = false;
        m_held = false;
        return held ? PressEnd::LetGo : PressEnd::Nothing;
    }
}
