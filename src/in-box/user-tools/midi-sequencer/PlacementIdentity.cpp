// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PlacementIdentity.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        template<typename TVisit>
        void ForEachPlacement(_Inout_ std::vector<Track>& tracks, _In_ TVisit const& visit)
        {
            for (auto& track : tracks)
            {
                for (auto& placement : track.Timeline)
                {
                    visit(placement);
                }

                ForEachPlacement(track.Children, visit);
            }
        }

        // Returns false to stop.
        template<typename TVisit>
        bool ForEachPlacementOf(_In_ std::vector<Track> const& tracks, _In_ TVisit const& visit)
        {
            for (auto const& track : tracks)
            {
                for (size_t i = 0; i < track.Timeline.size(); ++i)
                {
                    if (!visit(track, i))
                    {
                        return false;
                    }
                }

                if (!ForEachPlacementOf(track.Children, visit))
                {
                    return false;
                }
            }

            return true;
        }
    }

    PlacementId PlacementIdSource::Next() noexcept
    {
        // 2^64 ids is more than a window can use; stopping short of wrapping keeps 0 meaning none.
        if (m_next == UINT64_MAX)
        {
            return m_next;
        }

        return m_next++;
    }

    _Use_decl_annotations_
    size_t AssignNewPlacementIds(std::vector<Track>& tracks, PlacementIdSource& source) noexcept
    {
        size_t given{ 0 };

        ForEachPlacement(tracks, [&](Placement& placement)
        {
            if (placement.RuntimeId == NoPlacementId)
            {
                placement.RuntimeId = source.Next();
                ++given;
            }
        });

        return given;
    }

    _Use_decl_annotations_
    void AssignAllPlacementIds(Sequence& sequence, PlacementIdSource& source) noexcept
    {
        ForEachPlacement(sequence.Tracks, [&](Placement& placement)
        {
            placement.RuntimeId = source.Next();
        });
    }

    _Use_decl_annotations_
    void ForgetPlacementIds(Track& track) noexcept
    {
        for (auto& placement : track.Timeline)
        {
            placement.RuntimeId = NoPlacementId;
        }

        ForEachPlacement(track.Children, [](Placement& placement)
        {
            placement.RuntimeId = NoPlacementId;
        });
    }

    _Use_decl_annotations_
    PlacementIdCheck CheckPlacementIds(std::vector<Track> const& tracks)
    {
        PlacementIdCheck check{};
        std::vector<std::pair<PlacementId, std::wstring const*>> seen{};

        ForEachPlacementOf(tracks, [&](Track const& track, size_t index)
        {
            auto const id = track.Timeline[index].RuntimeId;

            if (id == NoPlacementId)
            {
                check.Problem = PlacementIdProblem::Missing;
                check.TrackId = track.Id;
                return false;
            }

            seen.emplace_back(id, &track.Id);
            return true;
        });

        if (!check.Passed())
        {
            return check;
        }

        std::sort(seen.begin(), seen.end(), [](auto const& a, auto const& b) { return a.first < b.first; });

        for (size_t i = 1; i < seen.size(); ++i)
        {
            if (seen[i].first == seen[i - 1].first)
            {
                check.Problem = PlacementIdProblem::Duplicate;
                check.TrackId = *seen[i].second;
                check.Id = seen[i].first;
                break;
            }
        }

        return check;
    }

    _Use_decl_annotations_
    std::optional<PlacementLocation> FindPlacementById(std::vector<Track> const& tracks, PlacementId id)
    {
        std::optional<PlacementLocation> found{};

        if (id == NoPlacementId)
        {
            return found;
        }

        ForEachPlacementOf(tracks, [&](Track const& track, size_t index)
        {
            if (track.Timeline[index].RuntimeId != id)
            {
                return true;
            }

            found = PlacementLocation{ track.Id, index };
            return false;
        });

        return found;
    }

    _Use_decl_annotations_
    PlacementId PlacementIdAt(Sequence const& sequence, std::wstring_view trackId, size_t index) noexcept
    {
        auto const track = FindTrack(sequence, trackId);
        return track != nullptr && index < track->Timeline.size() ? track->Timeline[index].RuntimeId : NoPlacementId;
    }
}
