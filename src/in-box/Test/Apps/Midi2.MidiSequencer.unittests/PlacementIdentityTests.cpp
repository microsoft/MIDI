// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PlacementIdentityTests.h"

#include "ClipSelection.h"
#include "PlacementIdentity.h"
#include "SequenceEdits.h"
#include "SequenceMerge.h"
#include "SequenceSerializer.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // Tracks a and b, and a folder f holding c. Every clip is the one notes clip k, a bar long.
    Sequence Song()
    {
        Sequence sequence{};

        Clip clip{};
        clip.Id = L"k";
        clip.Name = L"k";
        clip.Length = Bar;
        sequence.Clips.push_back(clip);

        auto const track = [](std::wstring id, std::vector<int64_t> bars)
        {
            Track made{};
            made.Id = id;
            made.Name = id;

            for (auto const at : bars)
            {
                made.Timeline.push_back(Placement{ L"k", at * Bar, 0 });
            }

            return made;
        };

        sequence.Tracks.push_back(track(L"a", { 0, 2, 4 }));
        sequence.Tracks.push_back(track(L"b", { 1, 3 }));

        Track folder{};
        folder.Id = L"f";
        folder.IsFolder = true;
        folder.Children.push_back(track(L"c", { 0, 8 }));
        sequence.Tracks.push_back(folder);

        return sequence;
    }

    std::vector<ClipRow> Rows()
    {
        return { ClipRow{ L"a", true }, ClipRow{ L"b", true }, ClipRow{ L"f", false }, ClipRow{ L"c", true } };
    }

    std::function<std::wstring()> ClipIds()
    {
        auto next = std::make_shared<int>(0);
        return [next] { return L"new-" + std::to_wstring(++*next); };
    }
}

void PlacementIdentityTests::IdsAreNotPartOfAPlacementsValue()
{
    Placement first{ L"k", Bar, 0 };
    Placement second{ L"k", Bar, 0 };
    first.RuntimeId = 1;
    second.RuntimeId = 2;

    VERIFY_IS_TRUE(first == second);

    second.Tick = 0;
    VERIFY_IS_FALSE(first == second);
}

void PlacementIdentityTests::IdsAreNeverSaved()
{
    auto sequence = Song();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    auto const text = WriteSequenceJson(sequence);

    Sequence clean = Song();
    VERIFY_ARE_EQUAL(WriteSequenceJson(clean), text);

    // Read back, nothing has an id until the window gives it one.
    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_ARE_EQUAL(static_cast<int>(PlacementIdProblem::Missing), static_cast<int>(CheckPlacementIds(read.Tracks).Problem));
}

void PlacementIdentityTests::EveryPlacementGetsAnIdIncludingInFolders()
{
    auto sequence = Song();
    PlacementIdSource source{};

    VERIFY_ARE_EQUAL(static_cast<int>(PlacementIdProblem::Missing), static_cast<int>(CheckPlacementIds(sequence.Tracks).Problem));

    AssignAllPlacementIds(sequence, source);

    VERIFY_IS_TRUE(CheckPlacementIds(sequence.Tracks).Passed());
    VERIFY_ARE_NOT_EQUAL(NoPlacementId, FindTrack(sequence, L"c")->Timeline[1].RuntimeId);
    VERIFY_ARE_EQUAL(PlacementId{ 8 }, source.Upcoming());
}

void PlacementIdentityTests::OnlyNewPlacementsGetAnId()
{
    auto sequence = Song();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    auto const kept = FindTrack(sequence, L"a")->Timeline[0].RuntimeId;
    FindTrack(sequence, L"a")->Timeline.push_back(Placement{ L"k", Bar * 10, 0 });

    VERIFY_ARE_EQUAL(size_t{ 1 }, AssignNewPlacementIds(sequence.Tracks, source));
    VERIFY_ARE_EQUAL(kept, FindTrack(sequence, L"a")->Timeline[0].RuntimeId);
    VERIFY_ARE_EQUAL(PlacementId{ 8 }, FindTrack(sequence, L"a")->Timeline.back().RuntimeId);
    VERIFY_IS_TRUE(CheckPlacementIds(sequence.Tracks).Passed());
    VERIFY_ARE_EQUAL(size_t{ 0 }, AssignNewPlacementIds(sequence.Tracks, source));
}

void PlacementIdentityTests::TheCheckFindsMissingAndDuplicateIds()
{
    auto sequence = Song();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    // The same id on two tracks, even inside a folder, is a duplicate. It's reported, not fixed.
    auto const id = FindTrack(sequence, L"a")->Timeline[1].RuntimeId;
    FindTrack(sequence, L"c")->Timeline[0].RuntimeId = id;

    auto const duplicate = CheckPlacementIds(sequence.Tracks);
    VERIFY_ARE_EQUAL(static_cast<int>(PlacementIdProblem::Duplicate), static_cast<int>(duplicate.Problem));
    VERIFY_ARE_EQUAL(id, duplicate.Id);
    VERIFY_ARE_EQUAL(id, FindTrack(sequence, L"c")->Timeline[0].RuntimeId);

    FindTrack(sequence, L"b")->Timeline[0].RuntimeId = NoPlacementId;
    auto const missing = CheckPlacementIds(sequence.Tracks);
    VERIFY_ARE_EQUAL(static_cast<int>(PlacementIdProblem::Missing), static_cast<int>(missing.Problem));
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, missing.TrackId);
}

void PlacementIdentityTests::AMovedPlacementKeepsItsIdOnAnotherTrack()
{
    auto sequence = Song();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    auto const id = FindTrack(sequence, L"a")->Timeline[2].RuntimeId;

    // a's bar 4 down a row and a bar on, to b's bar 5.
    auto const moved = ShiftClips(sequence, Rows(), { ClipRef{ L"a", 2 } }, ClipShift{ Bar, 1 }, false);

    VERIFY_ARE_EQUAL(size_t{ 1 }, moved.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, moved[0].TrackId);
    VERIFY_ARE_EQUAL(id, FindTrack(sequence, L"b")->Timeline[moved[0].Placement].RuntimeId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, FindTrack(sequence, L"a")->Timeline.size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, AssignNewPlacementIds(sequence.Tracks, source));
    VERIFY_IS_TRUE(CheckPlacementIds(sequence.Tracks).Passed());
}

void PlacementIdentityTests::CopiesPastesAndDuplicatesAreNew()
{
    auto sequence = Song();
    auto const rows = Rows();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    auto const original = FindTrack(sequence, L"a")->Timeline[0].RuntimeId;

    auto const copies = ShiftClips(sequence, rows, { ClipRef{ L"a", 0 } }, ClipShift{ Bar * 20, 0 }, true);
    VERIFY_ARE_EQUAL(NoPlacementId, FindTrack(sequence, L"a")->Timeline[copies[0].Placement].RuntimeId);
    VERIFY_ARE_EQUAL(original, FindTrack(sequence, L"a")->Timeline[0].RuntimeId);

    auto const duplicates = DuplicateClips(sequence, rows, { ClipRef{ L"b", 0 } });
    VERIFY_ARE_EQUAL(NoPlacementId, FindTrack(sequence, L"b")->Timeline[duplicates[0].Placement].RuntimeId);

    auto const copied = CopyClips(sequence, rows, { ClipRef{ L"a", 1 } });
    VERIFY_ARE_EQUAL(NoPlacementId, copied[0].Placed.RuntimeId);

    auto const pasted = PasteClips(sequence, rows, 3, Bar * 40, copied);
    VERIFY_IS_TRUE(pasted.has_value());
    VERIFY_ARE_EQUAL(NoPlacementId, FindTrack(sequence, L"c")->Timeline[(*pasted)[0].Placement].RuntimeId);

    // Each new one gets its own, and the originals keep theirs.
    VERIFY_ARE_EQUAL(size_t{ 3 }, AssignNewPlacementIds(sequence.Tracks, source));
    VERIFY_IS_TRUE(CheckPlacementIds(sequence.Tracks).Passed());
}

void PlacementIdentityTests::ASplitKeepsTheIdOnTheLeft()
{
    auto sequence = Song();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    auto const id = FindTrack(sequence, L"a")->Timeline[1].RuntimeId;

    auto const added = SplitPlacement(sequence, L"a", 1, Bar * 2 + Bar / 2, ClipIds(), L"right");
    VERIFY_IS_FALSE(added.empty());

    auto const& timeline = FindTrack(sequence, L"a")->Timeline;
    auto const left = std::find_if(timeline.begin(), timeline.end(), [](Placement const& p) { return p.Tick == Bar * 2; });
    auto const right = std::find_if(timeline.begin(), timeline.end(), [](Placement const& p) { return p.Tick == Bar * 2 + Bar / 2; });

    VERIFY_IS_TRUE(left != timeline.end());
    VERIFY_IS_TRUE(right != timeline.end());
    VERIFY_ARE_EQUAL(id, left->RuntimeId);
    VERIFY_ARE_EQUAL(NoPlacementId, right->RuntimeId);
}

void PlacementIdentityTests::ADuplicatedTrackHasNewPlacements()
{
    auto sequence = Song();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    size_t counter{ 0 };
    auto const made = DuplicateTrack(sequence, L"a", L"a copy", [&](wchar_t const* prefix)
    {
        return std::wstring{ prefix } + std::to_wstring(++counter);
    });

    VERIFY_IS_FALSE(made.TrackId.empty());

    for (auto const& placement : FindTrack(sequence, made.TrackId)->Timeline)
    {
        VERIFY_ARE_EQUAL(NoPlacementId, placement.RuntimeId);
    }

    VERIFY_ARE_EQUAL(size_t{ 3 }, AssignNewPlacementIds(sequence.Tracks, source));
    VERIFY_IS_TRUE(CheckPlacementIds(sequence.Tracks).Passed());
}

void PlacementIdentityTests::FindingByIdFollowsTheMove()
{
    auto sequence = Song();
    PlacementIdSource source{};
    AssignAllPlacementIds(sequence, source);

    auto const id = PlacementIdAt(sequence, L"a", 0);
    VERIFY_ARE_NOT_EQUAL(NoPlacementId, id);
    VERIFY_ARE_EQUAL(NoPlacementId, PlacementIdAt(sequence, L"a", 99));
    VERIFY_ARE_EQUAL(NoPlacementId, PlacementIdAt(sequence, L"nowhere", 0));

    // To the end of c, inside the folder.
    ShiftClips(sequence, Rows(), { ClipRef{ L"a", 0 } }, ClipShift{ Bar * 12, 3 }, false);

    auto const found = FindPlacementById(sequence.Tracks, id);
    VERIFY_IS_TRUE(found.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"c" }, found->TrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, found->Index);

    VERIFY_IS_FALSE(FindPlacementById(sequence.Tracks, NoPlacementId).has_value());
    VERIFY_IS_FALSE(FindPlacementById(sequence.Tracks, source.Upcoming()).has_value());
}
