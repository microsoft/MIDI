// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ClipSelection.h"

#include <algorithm>
#include <map>

#include "SequenceMerge.h"

namespace midisequencer
{
    namespace
    {
        bool StartsEarlier(Placement const& a, Placement const& b) noexcept
        {
            return a.Tick < b.Tick;
        }

        // A track's placements by start, as indexes.
        std::vector<size_t> InOrder(Track const& track)
        {
            std::vector<size_t> order(track.Timeline.size());

            for (size_t i = 0; i < order.size(); ++i)
            {
                order[i] = i;
            }

            std::stable_sort(order.begin(), order.end(), [&track](size_t a, size_t b) { return track.Timeline[a].Tick < track.Timeline[b].Tick; });
            return order;
        }

        // A clip that can be acted on: on a shown row that holds clips.
        struct Located
        {
            ClipRef Ref{};
            size_t Row{ 0 };
            Placement Placed{};
        };

        std::vector<Located> Locate(Sequence const& sequence, std::vector<ClipRow> const& rows, std::vector<ClipRef> const& clips)
        {
            std::vector<Located> found{};

            for (auto const& ref : clips)
            {
                auto const row = RowOfTrack(rows, ref.TrackId);
                auto const track = FindTrack(sequence, ref.TrackId);

                if (!row.has_value() || track == nullptr || track->IsFolder || ref.Placement >= track->Timeline.size())
                {
                    continue;
                }

                // The same placement twice counts once.
                if (std::any_of(found.begin(), found.end(), [&ref](Located const& other) { return other.Ref == ref; }))
                {
                    continue;
                }

                found.push_back(Located{ ref, *row, track->Timeline[ref.Placement] });
            }

            return found;
        }

        // Adds placements to tracks, keeps each track in order, and says where each one went.
        std::vector<ClipRef> AddPlacements(Sequence& sequence, std::vector<std::pair<std::wstring, Placement>> const& additions)
        {
            std::vector<ClipRef> placed(additions.size());

            for (auto const& [trackId, placement] : additions)
            {
                if (auto track = FindTrack(sequence, trackId); track != nullptr && !track->IsFolder)
                {
                    track->Timeline.push_back(placement);
                }
            }

            std::map<std::wstring, std::vector<bool>> claimed{};

            for (size_t i = 0; i < additions.size(); ++i)
            {
                auto const& [trackId, placement] = additions[i];
                auto track = FindTrack(sequence, trackId);

                if (track == nullptr || track->IsFolder)
                {
                    continue;
                }

                auto [entry, inserted] = claimed.try_emplace(trackId);

                if (inserted)
                {
                    std::stable_sort(track->Timeline.begin(), track->Timeline.end(), StartsEarlier);
                    entry->second.assign(track->Timeline.size(), false);
                }

                // The last one alike is the one just added: stable_sort keeps the order they had.
                // A moved placement is found by its id; a new one has none yet, like no other.
                for (size_t at = track->Timeline.size(); at-- > 0;)
                {
                    if (!entry->second[at] && track->Timeline[at] == placement && track->Timeline[at].RuntimeId == placement.RuntimeId)
                    {
                        entry->second[at] = true;
                        placed[i] = ClipRef{ trackId, at };
                        break;
                    }
                }
            }

            return placed;
        }
    }

    _Use_decl_annotations_
    std::optional<size_t> RowOfTrack(std::vector<ClipRow> const& rows, std::wstring_view trackId) noexcept
    {
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].TrackId == trackId)
            {
                return i;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool IsValidClipRef(Sequence const& sequence, ClipRef const& ref) noexcept
    {
        auto const track = FindTrack(sequence, ref.TrackId);
        return track != nullptr && !track->IsFolder && ref.Placement < track->Timeline.size();
    }

    _Use_decl_annotations_
    std::vector<ClipRef> ClipsBetween(Sequence const& sequence, std::vector<ClipRow> const& rows, ClipRef const& anchor, ClipRef const& clicked)
    {
        auto const ends = Locate(sequence, rows, { anchor, clicked });

        if (ends.empty())
        {
            return {};
        }

        if (ends.size() == 1)
        {
            return { ends.front().Ref };
        }

        auto const firstRow = std::min(ends[0].Row, ends[1].Row);
        auto const lastRow = std::max(ends[0].Row, ends[1].Row);
        auto const fromTick = std::min(ends[0].Placed.Tick, ends[1].Placed.Tick);
        auto const toTick = std::max(ends[0].Placed.Tick, ends[1].Placed.Tick);

        std::vector<ClipRef> result{};

        for (auto row = firstRow; row <= lastRow; ++row)
        {
            auto const track = FindTrack(sequence, rows[row].TrackId);

            if (track == nullptr || track->IsFolder || !rows[row].HoldsClips)
            {
                continue;
            }

            for (auto const i : InOrder(*track))
            {
                auto const tick = track->Timeline[i].Tick;

                if (tick >= fromTick && tick <= toTick)
                {
                    result.push_back(ClipRef{ track->Id, i });
                }
            }
        }

        return result;
    }

    _Use_decl_annotations_
    std::vector<ClipRef> ClipsInBox(Sequence const& sequence, std::vector<ClipRow> const& rows, size_t firstRow, size_t lastRow, int64_t fromTick, int64_t toTick)
    {
        std::vector<ClipRef> result{};

        if (rows.empty())
        {
            return result;
        }

        if (firstRow > lastRow)
        {
            std::swap(firstRow, lastRow);
        }

        if (fromTick > toTick)
        {
            std::swap(fromTick, toTick);
        }

        lastRow = std::min(lastRow, rows.size() - 1);

        for (auto row = firstRow; row <= lastRow; ++row)
        {
            auto const track = FindTrack(sequence, rows[row].TrackId);

            if (track == nullptr || track->IsFolder || !rows[row].HoldsClips)
            {
                continue;
            }

            for (auto const i : InOrder(*track))
            {
                auto const& placement = track->Timeline[i];
                auto const end = placement.Tick + PlacementLength(sequence, placement);

                if (placement.Tick <= toTick && end > fromTick)
                {
                    result.push_back(ClipRef{ track->Id, i });
                }
            }
        }

        return result;
    }

    _Use_decl_annotations_
    std::vector<ClipRef> AllClips(Sequence const& sequence, std::vector<ClipRow> const& rows)
    {
        std::vector<ClipRef> result{};

        for (auto const& row : rows)
        {
            auto const track = FindTrack(sequence, row.TrackId);

            if (track == nullptr || track->IsFolder || !row.HoldsClips)
            {
                continue;
            }

            for (auto const i : InOrder(*track))
            {
                result.push_back(ClipRef{ track->Id, i });
            }
        }

        return result;
    }

    _Use_decl_annotations_
    std::optional<ClipShift> FitClipShift(Sequence const& sequence, std::vector<ClipRow> const& rows, std::vector<ClipRef> const& clips, ClipShift wanted)
    {
        auto const found = Locate(sequence, rows, clips);

        if (found.empty())
        {
            return std::nullopt;
        }

        auto earliest = found.front().Placed.Tick;
        auto top = found.front().Row;
        auto bottom = found.front().Row;

        for (auto const& clip : found)
        {
            earliest = std::min(earliest, clip.Placed.Tick);
            top = std::min(top, clip.Row);
            bottom = std::max(bottom, clip.Row);
        }

        auto shift = wanted;
        shift.Ticks = std::max(shift.Ticks, -earliest);
        shift.Rows = std::clamp<int64_t>(shift.Rows, -static_cast<int64_t>(top), static_cast<int64_t>(rows.size() - 1 - bottom));

        for (auto const& clip : found)
        {
            auto const& target = rows[static_cast<size_t>(static_cast<int64_t>(clip.Row) + shift.Rows)];
            auto const track = FindTrack(sequence, target.TrackId);

            if (!target.HoldsClips || track == nullptr || track->IsFolder)
            {
                return std::nullopt;
            }
        }

        return shift;
    }

    _Use_decl_annotations_
    std::vector<ClipRef> ShiftClips(Sequence& sequence, std::vector<ClipRow> const& rows, std::vector<ClipRef> const& clips, ClipShift shift, bool copy)
    {
        auto const fitted = FitClipShift(sequence, rows, clips, shift);

        if (!fitted.has_value() || *fitted != shift)
        {
            return {};
        }

        auto const found = Locate(sequence, rows, clips);
        std::vector<std::pair<std::wstring, Placement>> additions{};

        for (auto const& clip : found)
        {
            auto moved = clip.Placed;
            moved.Tick += shift.Ticks;

            // A move keeps its id; a copy gets one of its own.
            if (copy)
            {
                moved.RuntimeId = NoPlacementId;
            }

            additions.emplace_back(rows[static_cast<size_t>(static_cast<int64_t>(clip.Row) + shift.Rows)].TrackId, moved);
        }

        if (!copy)
        {
            std::vector<ClipRef> taken{};

            for (auto const& clip : found)
            {
                taken.push_back(clip.Ref);
            }

            RemoveClips(sequence, taken);
        }

        return AddPlacements(sequence, additions);
    }

    _Use_decl_annotations_
    std::vector<ClipRef> DuplicateClips(Sequence& sequence, std::vector<ClipRow> const& rows, std::vector<ClipRef> const& clips)
    {
        auto const found = Locate(sequence, rows, clips);

        if (found.empty())
        {
            return {};
        }

        auto start = found.front().Placed.Tick;
        auto end = start;

        for (auto const& clip : found)
        {
            start = std::min(start, clip.Placed.Tick);
            end = std::max(end, clip.Placed.Tick + PlacementLength(sequence, clip.Placed));
        }

        std::vector<std::pair<std::wstring, Placement>> additions{};

        for (auto const& clip : found)
        {
            auto copy = clip.Placed;
            copy.Tick += end - start;
            copy.RuntimeId = NoPlacementId;
            additions.emplace_back(clip.Ref.TrackId, copy);
        }

        return AddPlacements(sequence, additions);
    }

    _Use_decl_annotations_
    void RemoveClips(Sequence& sequence, std::vector<ClipRef> const& clips)
    {
        std::map<std::wstring, std::vector<size_t>> byTrack{};

        for (auto const& ref : clips)
        {
            byTrack[ref.TrackId].push_back(ref.Placement);
        }

        for (auto& [trackId, indexes] : byTrack)
        {
            auto track = FindTrack(sequence, trackId);

            if (track == nullptr)
            {
                continue;
            }

            // From the last, so the ones before keep their places.
            std::sort(indexes.begin(), indexes.end());
            indexes.erase(std::unique(indexes.begin(), indexes.end()), indexes.end());

            for (auto it = indexes.rbegin(); it != indexes.rend(); ++it)
            {
                if (*it < track->Timeline.size())
                {
                    track->Timeline.erase(track->Timeline.begin() + static_cast<ptrdiff_t>(*it));
                }
            }
        }
    }

    _Use_decl_annotations_
    std::vector<CopiedClip> CopyClips(Sequence const& sequence, std::vector<ClipRow> const& rows, std::vector<ClipRef> const& clips)
    {
        auto const found = Locate(sequence, rows, clips);
        std::vector<CopiedClip> copied{};

        if (found.empty())
        {
            return copied;
        }

        auto earliest = found.front().Placed.Tick;
        auto top = found.front().Row;

        for (auto const& clip : found)
        {
            earliest = std::min(earliest, clip.Placed.Tick);
            top = std::min(top, clip.Row);
        }

        for (auto const& clip : found)
        {
            CopiedClip copy{};
            copy.Placed = clip.Placed;
            copy.Placed.Tick -= earliest;

            // What's copied isn't on the timeline: each paste makes new placements.
            copy.Placed.RuntimeId = NoPlacementId;
            copy.RowOffset = static_cast<int64_t>(clip.Row - top);
            copied.push_back(std::move(copy));
        }

        return copied;
    }

    _Use_decl_annotations_
    std::optional<std::vector<ClipRef>> PasteClips(Sequence& sequence, std::vector<ClipRow> const& rows, size_t row, int64_t tick, std::vector<CopiedClip> const& copied)
    {
        if (copied.empty() || rows.empty() || row >= rows.size())
        {
            return std::nullopt;
        }

        int64_t deepest{ 0 };

        for (auto const& clip : copied)
        {
            if (clip.RowOffset < 0)
            {
                return std::nullopt;
            }

            deepest = std::max(deepest, clip.RowOffset);
        }

        if (deepest >= static_cast<int64_t>(rows.size()))
        {
            return std::nullopt;
        }

        auto const base = std::min<int64_t>(static_cast<int64_t>(row), static_cast<int64_t>(rows.size()) - 1 - deepest);
        std::vector<std::pair<std::wstring, Placement>> additions{};

        for (auto const& clip : copied)
        {
            auto const& target = rows[static_cast<size_t>(base + clip.RowOffset)];
            auto const track = FindTrack(sequence, target.TrackId);

            if (!target.HoldsClips || track == nullptr || track->IsFolder)
            {
                return std::nullopt;
            }

            auto placed = clip.Placed;
            placed.Tick = std::max<int64_t>(0, tick) + clip.Placed.Tick;
            placed.RuntimeId = NoPlacementId;
            additions.emplace_back(target.TrackId, placed);
        }

        return AddPlacements(sequence, additions);
    }

    _Use_decl_annotations_
    std::optional<size_t> NearestClip(Sequence const& sequence, Track const& track, int64_t tick) noexcept
    {
        std::optional<size_t> best{};
        int64_t bestDistance{ INT64_MAX };

        for (size_t i = 0; i < track.Timeline.size(); ++i)
        {
            auto const& placement = track.Timeline[i];
            auto const end = placement.Tick + PlacementLength(sequence, placement);
            auto const distance = tick < placement.Tick ? placement.Tick - tick : tick >= end ? tick - end + 1 : 0;

            if (distance < bestDistance || (distance == bestDistance && best.has_value() && placement.Tick < track.Timeline[*best].Tick))
            {
                best = i;
                bestDistance = distance;
            }
        }

        return best;
    }
}
