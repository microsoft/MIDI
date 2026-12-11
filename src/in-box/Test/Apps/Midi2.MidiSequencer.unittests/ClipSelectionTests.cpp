// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ClipSelectionTests.h"

#include "ClipSelection.h"

#include <algorithm>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // Rows a, b, a folder f, then c. Each clip is a bar long.
    Sequence ThreeTracks()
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

        sequence.Tracks.push_back(track(L"a", { 0, 2, 4, 6 }));
        sequence.Tracks.push_back(track(L"b", { 1, 3, 5 }));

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

    std::vector<int64_t> Bars(Sequence const& sequence, std::wstring const& trackId)
    {
        std::vector<int64_t> bars{};

        for (auto const& placement : FindTrack(sequence, trackId)->Timeline)
        {
            bars.push_back(placement.Tick / Bar);
        }

        return bars;
    }
}

void ClipSelectionTests::ShiftClickOnOneTrackPicksTheClipsBetween()
{
    auto const sequence = ThreeTracks();
    auto const picked = ClipsBetween(sequence, Rows(), ClipRef{ L"a", 3 }, ClipRef{ L"a", 1 });

    VERIFY_ARE_EQUAL(size_t{ 3 }, picked.size());
    VERIFY_IS_TRUE(picked[0] == (ClipRef{ L"a", 1 }));
    VERIFY_IS_TRUE(picked[1] == (ClipRef{ L"a", 2 }));
    VERIFY_IS_TRUE(picked[2] == (ClipRef{ L"a", 3 }));
}

void ClipSelectionTests::ModifiersOnlyKeepAnExistingClipSelection()
{
    for (auto const control : { false, true })
    {
        for (auto const shift : { false, true })
        {
            // With no selection, a right edge still resizes even with either modifier held.
            auto const first = SelectionForClipPress(control, shift, true, 0, SIZE_MAX);
            VERIFY_IS_FALSE(first.Keep());
            VERIFY_IS_FALSE(first.Pick);
            VERIFY_IS_FALSE(first.Range);
        }
    }
    auto const toggle = SelectionForClipPress(true, true, true, 1, 0);
    VERIFY_IS_TRUE(toggle.Pick);
    VERIFY_IS_FALSE(toggle.Range);
    VERIFY_IS_TRUE(toggle.Keep());
    auto const range = SelectionForClipPress(false, true, true, 1, 0);
    VERIFY_IS_TRUE(range.Range);
    VERIFY_IS_TRUE(range.Keep());
    VERIFY_IS_FALSE(SelectionForClipPress(false, false, true, 1, 0).Keep());
    VERIFY_IS_FALSE(SelectionForClipPress(true, true, false, 1, 0).Keep());
    VERIFY_IS_TRUE(SelectionForClipPress(true, false, true, SIZE_MAX, SIZE_MAX).AddBox);
}

void ClipSelectionTests::ShiftClickAcrossTracksPicksTheRectangle()
{
    auto const sequence = ThreeTracks();

    // From bar 2 on a to bar 8 on c: every clip starting in bars 2 to 8 on a, b and c, none on the folder.
    auto const picked = ClipsBetween(sequence, Rows(), ClipRef{ L"a", 1 }, ClipRef{ L"c", 1 });

    VERIFY_ARE_EQUAL(size_t{ 6 }, picked.size());
    VERIFY_ARE_EQUAL(size_t{ 3 }, static_cast<size_t>(std::count_if(picked.begin(), picked.end(), [](ClipRef const& r) { return r.TrackId == L"a"; })));
    VERIFY_ARE_EQUAL(size_t{ 2 }, static_cast<size_t>(std::count_if(picked.begin(), picked.end(), [](ClipRef const& r) { return r.TrackId == L"b"; })));
    VERIFY_IS_TRUE(std::find(picked.begin(), picked.end(), ClipRef{ L"c", 1 }) != picked.end());
    VERIFY_IS_TRUE(std::find(picked.begin(), picked.end(), ClipRef{ L"c", 0 }) == picked.end());
}

void ClipSelectionTests::ABoxPicksTheClipsItTouches()
{
    auto const sequence = ThreeTracks();

    // Half way through bar 1 to the start of bar 3, on a and b: a's bar 2 clip, and b's bar 1 and bar 3.
    auto const picked = ClipsInBox(sequence, Rows(), 1, 0, Bar * 3, Bar + Bar / 2);

    VERIFY_ARE_EQUAL(size_t{ 3 }, picked.size());
    VERIFY_IS_TRUE(picked[0] == (ClipRef{ L"a", 1 }));
    VERIFY_IS_TRUE(picked[1] == (ClipRef{ L"b", 0 }));
    VERIFY_IS_TRUE(picked[2] == (ClipRef{ L"b", 1 }));
}

void ClipSelectionTests::MovingSeveralClipsKeepsTheirSpacingAndRows()
{
    auto sequence = ThreeTracks();
    auto const rows = Rows();
    std::vector<ClipRef> const picked{ ClipRef{ L"a", 0 }, ClipRef{ L"a", 1 } };

    auto const shift = FitClipShift(sequence, rows, picked, ClipShift{ Bar * 10, 1 });
    VERIFY_IS_TRUE(shift.has_value());

    auto const moved = ShiftClips(sequence, rows, picked, *shift, false);

    VERIFY_ARE_EQUAL(size_t{ 2 }, moved.size());
    VERIFY_IS_TRUE((Bars(sequence, L"a") == std::vector<int64_t>{ 4, 6 }));
    VERIFY_IS_TRUE((Bars(sequence, L"b") == std::vector<int64_t>{ 1, 3, 5, 10, 12 }));
    VERIFY_IS_TRUE(moved[0] == (ClipRef{ L"b", 3 }));
    VERIFY_IS_TRUE(moved[1] == (ClipRef{ L"b", 4 }));
}

void ClipSelectionTests::AMoveStopsAtTheStartAndTheLastRow()
{
    auto const sequence = ThreeTracks();
    auto const rows = Rows();

    // b's bar 3 and c's bar 8: two bars back and down are as far as they go, since c is the last row.
    auto const shift = FitClipShift(sequence, rows, { ClipRef{ L"b", 1 }, ClipRef{ L"c", 1 } }, ClipShift{ -Bar * 10, 0 });
    VERIFY_IS_TRUE(shift.has_value());
    VERIFY_ARE_EQUAL(-Bar * 3, shift->Ticks);

    auto const down = FitClipShift(sequence, rows, { ClipRef{ L"c", 1 } }, ClipShift{ 0, 5 });
    VERIFY_IS_TRUE(down.has_value());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, down->Rows);
}

void ClipSelectionTests::AMoveOntoAFolderIsRefused()
{
    auto const sequence = ThreeTracks();

    // a and b down one row: b's clips would land on the folder.
    VERIFY_IS_FALSE(FitClipShift(sequence, Rows(), { ClipRef{ L"a", 0 }, ClipRef{ L"b", 0 } }, ClipShift{ 0, 1 }).has_value());

    // Down three rows stops at two, since b is then on the last row, and a's lands on the folder.
    VERIFY_IS_FALSE(FitClipShift(sequence, Rows(), { ClipRef{ L"a", 0 }, ClipRef{ L"b", 0 } }, ClipShift{ 0, 3 }).has_value());
}

void ClipSelectionTests::CopyingSeveralClipsLeavesTheOriginals()
{
    auto sequence = ThreeTracks();
    auto const rows = Rows();
    std::vector<ClipRef> const picked{ ClipRef{ L"a", 0 }, ClipRef{ L"b", 0 } };

    auto const copies = ShiftClips(sequence, rows, picked, ClipShift{ Bar * 20, 0 }, true);

    VERIFY_ARE_EQUAL(size_t{ 2 }, copies.size());
    VERIFY_IS_TRUE((Bars(sequence, L"a") == std::vector<int64_t>{ 0, 2, 4, 6, 20 }));
    VERIFY_IS_TRUE((Bars(sequence, L"b") == std::vector<int64_t>{ 1, 3, 5, 21 }));
}

void ClipSelectionTests::DuplicatingSeveralClipsPlacesThemAfterTheLast()
{
    auto sequence = ThreeTracks();

    // a's bar 0 and b's bar 1 end at bar 2, so the copies go two bars later.
    auto const copies = DuplicateClips(sequence, Rows(), { ClipRef{ L"a", 0 }, ClipRef{ L"b", 0 } });

    VERIFY_ARE_EQUAL(size_t{ 2 }, copies.size());
    VERIFY_IS_TRUE((Bars(sequence, L"a") == std::vector<int64_t>{ 0, 2, 2, 4, 6 }));
    VERIFY_IS_TRUE((Bars(sequence, L"b") == std::vector<int64_t>{ 1, 3, 3, 5 }));
    VERIFY_IS_TRUE(copies[0] == (ClipRef{ L"a", 2 }));
    VERIFY_IS_TRUE(copies[1] == (ClipRef{ L"b", 2 }));
}

void ClipSelectionTests::PastedClipsKeepTheirTimeAndRowOffsets()
{
    auto sequence = ThreeTracks();
    auto const rows = Rows();
    auto const copied = CopyClips(sequence, rows, { ClipRef{ L"a", 1 }, ClipRef{ L"b", 1 } });

    VERIFY_ARE_EQUAL(size_t{ 2 }, copied.size());

    // Onto b at bar 30: a's lands on b and b's on the folder, so it's refused.
    VERIFY_IS_FALSE(PasteClips(sequence, rows, 1, Bar * 30, copied).has_value());

    // Onto a at bar 30, one bar apart as they were.
    auto const pasted = PasteClips(sequence, rows, 0, Bar * 30, copied);
    VERIFY_IS_TRUE(pasted.has_value());
    VERIFY_IS_TRUE((Bars(sequence, L"a") == std::vector<int64_t>{ 0, 2, 4, 6, 30 }));
    VERIFY_IS_TRUE((Bars(sequence, L"b") == std::vector<int64_t>{ 1, 3, 5, 31 }));

    // Onto the last row, two rows of clips move up a row to fit, which puts one on the folder.
    VERIFY_IS_FALSE(PasteClips(sequence, rows, 3, Bar * 40, copied).has_value());

    auto const single = CopyClips(sequence, rows, { ClipRef{ L"a", 0 } });
    VERIFY_IS_TRUE(PasteClips(sequence, rows, 3, Bar * 40, single).has_value());
    VERIFY_IS_TRUE((Bars(sequence, L"c") == std::vector<int64_t>{ 0, 8, 40 }));
}

void ClipSelectionTests::TheNearestClipIsTheOnePlayingThenTheClosest()
{
    auto const sequence = ThreeTracks();
    auto const& b = *FindTrack(sequence, L"b");

    VERIFY_ARE_EQUAL(size_t{ 1 }, NearestClip(sequence, b, Bar * 3 + 10).value());
    VERIFY_ARE_EQUAL(size_t{ 0 }, NearestClip(sequence, b, 0).value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, NearestClip(sequence, b, Bar * 40).value());

    Track empty{};
    VERIFY_IS_FALSE(NearestClip(sequence, empty, 0).has_value());
}
