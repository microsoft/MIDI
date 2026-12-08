// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppSelectionTests.h"

#include "AppSelection.h"
#include "AppDocument.h"
#include "SequenceEdits.h"

#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;
    constexpr DocumentId Open{ 7 };

    // Track a has clip k at bars 0 and 2, and clip m at bar 4. Track b has k at bar 1. Every
    // placement has an id.
    Sequence Song(PlacementIdSource& ids)
    {
        Sequence sequence{};

        for (auto const* id : { L"k", L"m" })
        {
            Clip clip{};
            clip.Id = id;
            clip.Name = id;
            clip.Length = Bar;
            sequence.Clips.push_back(clip);
        }

        Track a{};
        a.Id = L"a";
        a.Timeline.push_back(Placement{ L"k", 0, 0 });
        a.Timeline.push_back(Placement{ L"k", 2 * Bar, 0 });
        a.Timeline.push_back(Placement{ L"m", 4 * Bar, 0 });

        Track b{};
        b.Id = L"b";
        b.Timeline.push_back(Placement{ L"k", Bar, 0 });

        sequence.Tracks.push_back(a);
        sequence.Tracks.push_back(b);
        AssignAllPlacementIds(sequence, ids);
        return sequence;
    }

    std::vector<Placement>& TimelineOf(Sequence& sequence, std::wstring_view trackId)
    {
        return FindTrack(sequence, trackId)->Timeline;
    }

    // Moves a placement to the end of another track, keeping its id, as a drag does.
    void Move(Sequence& sequence, std::wstring_view from, size_t index, std::wstring_view to)
    {
        auto& source = TimelineOf(sequence, from);
        auto const placement = source[index];
        source.erase(source.begin() + static_cast<std::ptrdiff_t>(index));
        TimelineOf(sequence, to).push_back(placement);
    }

    // The main placement on track a, with others picked with it.
    AppSelection Selected(size_t main, std::vector<ClipRef> more)
    {
        AppSelection selection{};
        selection.TrackId = L"a";
        selection.Placement = main;
        selection.TrackIds = { L"a" };
        selection.AnchorTrackId = L"a";
        selection.More = std::move(more);
        selection.MoreAnchor = main;
        selection.MoreTrackId = L"a";
        return selection;
    }
}

void AppSelectionTests::TheOthersCountOnlyWithTheClipTheyWerePickedWith()
{
    PlacementIdSource ids{};
    auto const song = Song(ids);

    auto selection = Selected(0, { ClipRef{ L"a", 1 }, ClipRef{ L"b", 0 }, ClipRef{ L"b", 9 } });

    auto clips = selection.Clips(song);
    VERIFY_ARE_EQUAL(size_t{ 3 }, clips.size());
    VERIFY_IS_TRUE(clips[0] == (ClipRef{ L"a", 0 }));
    VERIFY_IS_TRUE(clips[1] == (ClipRef{ L"a", 1 }));
    VERIFY_IS_TRUE(clips[2] == (ClipRef{ L"b", 0 }));

    // Another placement became the selected one, so the others no longer count.
    selection.Placement = 2;
    clips = selection.Clips(song);
    VERIFY_ARE_EQUAL(size_t{ 1 }, clips.size());
    VERIFY_IS_TRUE(clips[0] == (ClipRef{ L"a", 2 }));

    selection.Placement = SIZE_MAX;
    VERIFY_IS_TRUE(selection.Clips(song).empty());
}

void AppSelectionTests::ClearForgetsTheCtrlSelectionAndTheSlot()
{
    auto selection = Selected(1, { ClipRef{ L"b", 0 } });
    selection.SlotTrackId = L"b";
    selection.Slot = 2;
    selection.EditorClipId = L"k";
    selection.EditorTrackId = L"a";

    selection.Clear();

    VERIFY_IS_TRUE(selection.TrackId.empty());
    VERIFY_ARE_EQUAL(SIZE_MAX, selection.Placement);
    VERIFY_IS_TRUE(selection.TrackIds.empty());
    VERIFY_IS_TRUE(selection.AnchorTrackId.empty());

    // Opening the same file again must not bring back the old Ctrl selection or slot.
    VERIFY_IS_TRUE(selection.More.empty());
    VERIFY_ARE_EQUAL(SIZE_MAX, selection.MoreAnchor);
    VERIFY_IS_TRUE(selection.MoreTrackId.empty());
    VERIFY_IS_TRUE(selection.SlotTrackId.empty());
    VERIFY_ARE_EQUAL(SIZE_MAX, selection.Slot);

    // The editor is closed and opened again by the song switch, not here.
    VERIFY_ARE_EQUAL(std::wstring{ L"k" }, selection.EditorClipId);
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, selection.EditorTrackId);
}

void AppSelectionTests::SnapshotNamesPlacementsByIdMainFirst()
{
    PlacementIdSource ids{};
    auto const song = Song(ids);
    auto const selection = Selected(1, { ClipRef{ L"b", 0 } });

    auto const snapshot = selection.Snapshot(Open, song);

    VERIFY_ARE_EQUAL(size_t{ 1 }, snapshot.TrackIds.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, snapshot.AnchorTrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, snapshot.Placements.size());
    VERIFY_IS_TRUE(snapshot.Placements[0] == (PlacementRef{ Open, PlacementIdAt(song, L"a", 1) }));
    VERIFY_IS_TRUE(snapshot.Placements[1] == (PlacementRef{ Open, PlacementIdAt(song, L"b", 0) }));
}

void AppSelectionTests::ResolveFindsPlacementsThatMovedInTheirTrack()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const remembered = Selected(1, { ClipRef{ L"a", 2 } }).Remember(Open, song);

    // An undo brings back a placement in front of them, so their indexes go up by one.
    Placement first{ L"m", 0, 0 };
    first.RuntimeId = ids.Next();
    auto& timeline = TimelineOf(song, L"a");
    timeline.insert(timeline.begin(), first);

    auto const restored = AppSelection::Resolve(remembered, Open, song);

    VERIFY_IS_TRUE(restored.Main.has_value());
    VERIFY_IS_TRUE(*restored.Main == (ClipRef{ L"a", 2 }));
    VERIFY_ARE_EQUAL(size_t{ 2 }, restored.Clips.size());
    VERIFY_IS_TRUE(restored.Clips[1] == (ClipRef{ L"a", 3 }));
    VERIFY_ARE_EQUAL(size_t{ 0 }, restored.Dropped);
}

void AppSelectionTests::ResolveFollowsAPlacementToAnotherTrack()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const remembered = Selected(0, {}).Remember(Open, song);

    Move(song, L"a", 0, L"b");

    auto const restored = AppSelection::Resolve(remembered, Open, song);

    VERIFY_IS_TRUE(restored.Main.has_value());
    VERIFY_IS_TRUE(*restored.Main == (ClipRef{ L"b", 1 }));
    VERIFY_ARE_EQUAL(size_t{ 0 }, restored.Dropped);
}

void AppSelectionTests::ResolveDropsWhatsGoneAndPicksTheNextMain()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const remembered = Selected(0, { ClipRef{ L"b", 0 } }).Remember(Open, song);

    auto& timeline = TimelineOf(song, L"a");
    timeline.erase(timeline.begin());

    auto const restored = AppSelection::Resolve(remembered, Open, song);

    VERIFY_IS_TRUE(restored.Main.has_value());
    VERIFY_IS_TRUE(*restored.Main == (ClipRef{ L"b", 0 }));
    VERIFY_ARE_EQUAL(size_t{ 1 }, restored.Clips.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, restored.Dropped);
}

void AppSelectionTests::ResolveInAnotherSongKeepsNothing()
{
    PlacementIdSource ids{};
    auto const song = Song(ids);
    auto const remembered = Selected(0, { ClipRef{ L"b", 0 } }).Remember(Open, song);

    // The same ids, but another song: nothing from the old one is selected in it.
    for (auto const other : { DocumentId{ Open + 1 }, NoDocument })
    {
        auto const restored = AppSelection::Resolve(remembered, other, song);

        VERIFY_IS_FALSE(restored.Main.has_value());
        VERIFY_IS_TRUE(restored.Clips.empty());
        VERIFY_ARE_EQUAL(size_t{ 2 }, restored.Dropped);
    }
}

void AppSelectionTests::TheEditorFollowsItsClipToAnotherTrack()
{
    PlacementIdSource ids{};
    auto song = Song(ids);

    AppSelection selection{};
    selection.EditorClipId = L"k";
    selection.EditorTrackId = L"a";

    auto const was = selection.EditorPlacementIds(song.Tracks);
    VERIFY_ARE_EQUAL(size_t{ 2 }, was.size());

    Move(song, L"a", 1, L"b");
    Move(song, L"a", 0, L"b");

    VERIFY_IS_TRUE(selection.FollowEditor(song.Tracks, was));
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, selection.EditorTrackId);
}

void AppSelectionTests::TheEditorStaysWhileItsClipIsStillOnItsTrack()
{
    PlacementIdSource ids{};
    auto song = Song(ids);

    AppSelection selection{};
    selection.EditorClipId = L"k";
    selection.EditorTrackId = L"a";

    auto const was = selection.EditorPlacementIds(song.Tracks);

    // One of the two moves; the other still plays on track a, as the editor always used it.
    Move(song, L"a", 0, L"b");

    VERIFY_IS_FALSE(selection.FollowEditor(song.Tracks, was));
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, selection.EditorTrackId);
}

void AppSelectionTests::TheEditorStaysWhenItsPlacementsAreGone()
{
    PlacementIdSource ids{};
    auto song = Song(ids);

    AppSelection selection{};
    selection.EditorClipId = L"k";
    selection.EditorTrackId = L"a";

    auto const was = selection.EditorPlacementIds(song.Tracks);

    // Deleted, not moved. Track b's own placement of k was never the editor's, so it isn't
    // followed either.
    auto& timeline = TimelineOf(song, L"a");
    timeline.erase(timeline.begin(), timeline.begin() + 2);

    VERIFY_IS_FALSE(selection.FollowEditor(song.Tracks, was));
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, selection.EditorTrackId);
}

void AppSelectionTests::ARejectedEditRestoresThePrimaryMultipleAndEditorContext()
{
    PlacementIdSource ids{};
    AppDocument document{};
    document.Replace(Song(ids), {}, false);
    auto& song = document.Song;
    auto selection = Selected(1, { ClipRef{ L"b", 0 } });
    selection.TrackIds = { L"a", L"b" };
    selection.AnchorTrackId = L"b";
    selection.SlotTrackId = L"b";
    selection.Slot = 2;
    selection.EditorClipId = L"k";
    selection.EditorTrackId = L"a";
    auto const selectedBefore = selection.CaptureBeforeEdit(document.Id(), song.Tracks);
    auto tracksBefore = song.Tracks;

    // The rejected edit both copies an id and changes what the window shows.
    song.Tracks[0].Timeline.insert(song.Tracks[0].Timeline.begin(), song.Tracks[1].Timeline[0]);
    selection.Clear();
    selection.TrackId = L"b";
    selection.Placement = 0;
    selection.EditorClipId = L"m";
    selection.EditorTrackId = L"b";

    ChangeList changes{};
    changes.push_back(MakeTracksChange(std::move(tracksBefore), song.Tracks));
    VERIFY_ARE_EQUAL(NoUndoStep, document.Undo.Commit(L"Refused copy", std::move(changes)));
    VERIFY_IS_TRUE(document.TakeRefusal().has_value());
    selection.RestoreBeforeEdit(selectedBefore, document.Id(), song);

    auto const restored = selection.Remember(document.Id(), song);
    VERIFY_ARE_EQUAL(size_t{ 2 }, restored.Placements.size());
    VERIFY_ARE_EQUAL(selectedBefore.Primary, restored.Placements[0]);
    VERIFY_ARE_EQUAL(selectedBefore.Additional[0], restored.Placements[1]);
    VERIFY_IS_TRUE(selection.TrackIds == selectedBefore.Values.TrackIds);
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, selection.AnchorTrackId);
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, selection.SlotTrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, selection.Slot);
    VERIFY_ARE_EQUAL(std::wstring{ L"k" }, selection.EditorClipId);
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, selection.EditorTrackId);
    VERIFY_IS_FALSE(document.Journal.CanUndo());
}

void AppSelectionTests::RestoringAnEditUsesIdsWithoutChoosingALinkedReplacement()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto selection = Selected(1, { ClipRef{ L"b", 0 } });
    selection.EditorClipId = L"k";
    selection.EditorTrackId = L"a";
    auto const before = selection.CaptureBeforeEdit(Open, song.Tracks);

    std::swap(song.Tracks[0].Timeline[0], song.Tracks[0].Timeline[1]);
    selection.Clear();
    selection.RestoreBeforeEdit(before, Open, song);
    VERIFY_ARE_EQUAL(size_t{ 0 }, selection.Placement);
    VERIFY_ARE_EQUAL(before.Primary, PlacementIdAt(song, selection.TrackId, selection.Placement));

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin());
    selection.RestoreBeforeEdit(before, Open, song);
    VERIFY_ARE_EQUAL(SIZE_MAX, selection.Placement);
    VERIFY_IS_TRUE(selection.More.empty());
    VERIFY_IS_TRUE(selection.EditorTrackId.empty());

    // A refusal from another song cannot put that song's old selection here.
    selection = Selected(1, {});
    selection.RestoreBeforeEdit(before, Open + 1, song);
    VERIFY_ARE_EQUAL(size_t{ 1 }, selection.Placement);
}
