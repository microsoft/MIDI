// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <WexTestClass.h>

#include "ClipEditorTabs.h"
#include "AppEditCommand.h"
#include "HarmonyFollow.h"
#include "SequencePatternEvents.h"

using namespace midisequencer;

namespace
{
    Sequence Song()
    {
        Sequence song{};
        Clip notes{};
        notes.Id = L"notes";
        Clip pattern{};
        pattern.Id = L"pattern";
        song.Clips = { notes, pattern };
        Track a{};
        a.Id = L"a";
        a.Timeline = { { L"notes", 0, 0, 1 }, { L"notes", 240, 0, 2 } };
        Track b{};
        b.Id = L"b";
        song.Tracks = { a, b };
        return song;
    }
}

class ClipEditorTabsTests : public WEX::TestClass<ClipEditorTabsTests>
{
public:
    BEGIN_TEST_CLASS(ClipEditorTabsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(LinkedPlacementFollowsItsOwnMoveAndNeverFallsBackAfterDelete);
    TEST_METHOD(OpeningOrRetargetingAnotherTabDoesNotReplaceItsNeighborsState);
    TEST_METHOD(ReplacingTheSongInvalidatesTabsEvenWhenIdsRepeat);
    TEST_METHOD(OnlySurvivingSelectedNotesAreRestored);
    TEST_METHOD(SavedPatternStepsComeBackOnlyToTheirOwnKindOfLane);
    TEST_METHOD(PatternEditorKeepsItsViewAndDialogOriginAcrossOtherEditors);
    TEST_METHOD(PendingEditsCannotFollowFocusOrAReopenedTab);
    TEST_METHOD(QueuedControlEditsCanFollowEachOtherButNotAnOutsideEdit);
    TEST_METHOD(NotePickerFollowsOnlyItsOwnEditsToTheOriginalTab);
    TEST_METHOD(PhysicalTargetsStayIndependentUntilTheirOwnOccurrenceChanges);
    TEST_METHOD(ReconciliationReplacesMovedPanesAndRetiresDeletedOnes);
    TEST_METHOD(ClipWideKeyUsesItsEarliestPlacementEvenAfterTheEditorLosesItsOwn);
    TEST_METHOD(FinishingOnePaneDrainsOnlyItsEditsAndRetirementDropsLateWork);
    TEST_METHOD(ClipboardWorkCannotResumeOnAReplacementRootForTheSameTab);
};

void ClipEditorTabsTests::LinkedPlacementFollowsItsOwnMoveAndNeverFallsBackAfterDelete()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    auto const tab = tabs.Find(10, L"notes");
    VERIFY_IS_NOT_NULL(tab);
    VERIFY_IS_NOT_NULL(tab->PlaybackPlacement(song));
    VERIFY_ARE_EQUAL(int64_t{ 240 }, tab->PlaybackPlacement(song)->Tick);

    song.Tracks[1].Timeline.push_back(song.Tracks[0].Timeline.back());
    song.Tracks[0].Timeline.pop_back();
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
    VERIFY_IS_TRUE(tabs.Reconcile(10, song).LostPlacement.empty());
    VERIFY_IS_TRUE(tab->Context.TrackId == L"b");
    VERIFY_ARE_EQUAL(PlacementId{ 2 }, tab->PlaybackPlacement(song)->RuntimeId);

    song.Tracks[1].Timeline[0] = { L"notes", 240, 0, 3 };
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
    auto const changed = tabs.Reconcile(10, song);
    VERIFY_IS_TRUE(changed.LostPlacement == std::vector<std::wstring>{ L"notes" });
    VERIFY_IS_TRUE(tab->PlaybackContextLost);
    VERIFY_IS_TRUE(tabs.Reconcile(10, song).LostPlacement.empty());
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"b" }) == StaleReason::None);
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"b", 3 }) == StaleReason::None);
    VERIFY_IS_FALSE(tab->PlaybackContextLost);
    VERIFY_ARE_EQUAL(PlacementId{ 3 }, tab->PlaybackPlacement(song)->RuntimeId);
}

void ClipEditorTabsTests::OpeningOrRetargetingAnotherTabDoesNotReplaceItsNeighborsState()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a" }) == StaleReason::None);
    auto notes = tabs.Find(10, L"notes");
    VERIFY_IS_NOT_NULL(notes);
    VERIFY_ARE_EQUAL(PlacementId{ 1 }, notes->Context.Placement);
    notes->View.NotesTool = RollTool::Strum;
    notes->View.Span = RollSpan{ 120, 0.5 };
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"b" }) == StaleReason::None);
    VERIFY_IS_NULL(tabs.Find(10, L"pattern")->PlaybackPlacement(song));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"b", 2 }) == StaleReason::TrackChanged);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"a", 1 }) == StaleReason::ObjectGone);
    VERIFY_ARE_EQUAL(PlacementId{ 1 }, notes->Context.Placement);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    VERIFY_IS_TRUE(notes->View.NotesTool == RollTool::Strum);
    VERIFY_ARE_EQUAL(120.0, notes->View.Span->ScrollTick);
    song.Clips.pop_back();
    VERIFY_IS_TRUE(tabs.Reconcile(10, song).Closed == std::vector<std::wstring>{ L"pattern" });
    VERIFY_IS_NOT_NULL(tabs.Find(10, L"notes"));
    VERIFY_IS_NULL(tabs.Find(10, L"pattern"));
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, song.Tracks[0].Timeline.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, song.Clips.size());
}

void ClipEditorTabsTests::ReplacingTheSongInvalidatesTabsEvenWhenIdsRepeat()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    tabs.Find(10, L"notes")->View.Notes = { Note{} };
    tabs.Reset(11);
    VERIFY_IS_NULL(tabs.Find(10, L"notes"));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::DocumentChanged);
    VERIFY_IS_TRUE(tabs.Open(song, { 11, L"notes", L"b" }) == StaleReason::None);
    VERIFY_IS_FALSE(tabs.Close(10, L"notes"));
    VERIFY_IS_NULL(tabs.Find(10, L"notes"));
    auto tab = tabs.Find(11, L"notes");
    VERIFY_IS_NOT_NULL(tab);
    VERIFY_IS_TRUE(tab->View.Notes.empty());
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
}

void ClipEditorTabsTests::OnlySurvivingSelectedNotesAreRestored()
{
    Note a{};
    a.Velocity = 100;
    Note b = a;
    b.StrumOffset = 1;
    Note c = a;
    c.Channel = 1;
    std::vector<Note> selected{ a, b, a };
    KeepExistingEditorNotes(selected, { c, a });
    VERIFY_IS_TRUE(selected == std::vector<Note>{ a });
}

void ClipEditorTabsTests::SavedPatternStepsComeBackOnlyToTheirOwnKindOfLane()
{
    PatternSettings pattern{};
    pattern.StepCount = 16;
    PatternLane kick{};
    kick.Id = L"kick";
    PatternLane snare{};
    snare.Id = L"snare";
    pattern.Lanes = { kick, snare };
    auto cutoff = MakePatternEventLane(LaneTarget::Controller, 74, 0, 16);
    cutoff.Id = L"cutoff";
    auto bend = MakePatternEventLane(LaneTarget::PitchBend, 0, 0, 16);
    bend.Id = L"bend";
    pattern.EventLanes = { cutoff, bend };

    ClipEditorView view{};
    view.PatternPicked = PatternPick::EventLane;
    view.PatternLaneId = L"bend";
    view.Step = 5;
    view.StepPickedByKeys = true;
    auto picked = FindSavedPatternPick(pattern, view);
    VERIFY_IS_TRUE(picked.Kind == PatternPick::EventLane);
    VERIFY_ARE_EQUAL(size_t{ 1 }, picked.Lane);
    VERIFY_ARE_EQUAL(uint16_t{ 5 }, picked.Step);
    VERIFY_IS_TRUE(picked.StepPickedByKeys);

    // An undo that moved the lane: it's found by its id, not where it was.
    std::swap(pattern.EventLanes[0], pattern.EventLanes[1]);
    picked = FindSavedPatternPick(pattern, view);
    VERIFY_IS_TRUE(picked.Kind == PatternPick::EventLane);
    VERIFY_ARE_EQUAL(size_t{ 0 }, picked.Lane);
    VERIFY_IS_TRUE(picked.StepPickedByKeys);

    // A lane's id only counts among lanes of the saved kind.
    view.PatternLaneId = L"kick";
    VERIFY_IS_TRUE(FindSavedPatternPick(pattern, view).Kind == PatternPick::None);
    VERIFY_IS_FALSE(FindSavedPatternPick(pattern, view).StepPickedByKeys);
    view.PatternPicked = PatternPick::NoteLane;
    picked = FindSavedPatternPick(pattern, view);
    VERIFY_IS_TRUE(picked.Kind == PatternPick::NoteLane);
    VERIFY_ARE_EQUAL(size_t{ 0 }, picked.Lane);
    VERIFY_ARE_EQUAL(uint16_t{ 5 }, picked.Step);
    VERIFY_IS_TRUE(picked.StepPickedByKeys);
    view.PatternLaneId = L"cutoff";
    VERIFY_IS_TRUE(FindSavedPatternPick(pattern, view).Kind == PatternPick::None);

    // A step past its lane's own end now restores nothing.
    view.PatternPicked = PatternPick::EventLane;
    view.Step = 10;
    pattern.LanesKeepLength = true;
    pattern.EventLanes[1].StepCount = 8;
    VERIFY_IS_TRUE(FindSavedPatternPick(pattern, view).Kind == PatternPick::None);
    VERIFY_IS_FALSE(FindSavedPatternPick(pattern, view).StepPickedByKeys);
    pattern.EventLanes[1].StepCount = 12;
    VERIFY_ARE_EQUAL(size_t{ 1 }, FindSavedPatternPick(pattern, view).Lane);

    // Nor does a lane that's gone, or a view with nothing picked.
    pattern.EventLanes.pop_back();
    VERIFY_IS_TRUE(FindSavedPatternPick(pattern, view).Kind == PatternPick::None);
    VERIFY_IS_FALSE(FindSavedPatternPick(pattern, view).StepPickedByKeys);
    view.PatternPicked = PatternPick::None;
    view.PatternLaneId = L"snare";
    view.Step = 0;
    VERIFY_IS_TRUE(FindSavedPatternPick(pattern, view).Kind == PatternPick::None);

    view.PatternPicked = PatternPick::NoteLane;
    view.StepPickedByKeys = false;
    VERIFY_IS_TRUE(FindSavedPatternPick(pattern, view).Kind == PatternPick::NoteLane);
    VERIFY_IS_FALSE(FindSavedPatternPick(pattern, view).StepPickedByKeys);
    view.PatternLaneId.clear();
    pattern.Lanes[0].Id.clear();
    VERIFY_IS_TRUE(FindSavedPatternPick(pattern, view).Kind == PatternPick::None);
}

void ClipEditorTabsTests::PatternEditorKeepsItsViewAndDialogOriginAcrossOtherEditors()
{
    auto song = Song();
    auto& patternClip = song.Clips[1];
    patternClip.Kind = ClipKind::Pattern;
    patternClip.Pattern.emplace();
    auto& pattern = *patternClip.Pattern;
    auto event = MakePatternEventLane(LaneTarget::Controller, 74, 3, 16);
    event.Id = L"cutoff";
    pattern.EventLanes = { event };
    song.Tracks[0].Destination.Channel = -1;
    song.Tracks[0].Timeline.push_back({ L"pattern", 0, 0, 3 });
    song.Tracks[0].Timeline.push_back({ L"pattern", 960, 0, 4 });
    song.Tracks[1].Destination.Channel = 5;
    song.Tracks[1].Timeline.push_back({ L"notes", 0, 0, 5 });

    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"a", 3 }) == StaleReason::None);
    auto const origin = tabs.Capture(10, L"pattern");
    ClipEditorInteraction dialog{ 20 };
    auto& view = tabs.Find(10, L"pattern")->View;
    view.PatternPicked = PatternPick::EventLane;
    view.PatternLaneId = event.Id;
    view.Step = 7;
    view.StepPickedByKeys = true;

    // The add-lane dialog uses this captured editor, not the other editor's forced channel.
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"b", 5 }) == StaleReason::None);
    auto const other = tabs.Capture(10, L"notes");
    VERIFY_ARE_EQUAL(int8_t{ -1 }, FindTrack(song, origin.Context.TrackId)->Destination.Channel);
    VERIFY_ARE_EQUAL(int8_t{ 5 }, FindTrack(song, other.Context.TrackId)->Destination.Channel);
    VERIFY_IS_TRUE(dialog.Check(tabs.Check(origin, 10, L"pattern"), 20) == StaleReason::None);
    VERIFY_IS_TRUE(dialog.Check(tabs.Check(origin, 10, L"pattern"), 21) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(dialog.Check(tabs.Check(origin, 11, L"pattern"), 20) == StaleReason::DocumentChanged);

    // Opening another occurrence preserves the view but invalidates the earlier dialog.
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"a", 4 }) == StaleReason::None);
    VERIFY_IS_TRUE(dialog.Check(tabs.Check(origin, 10, L"pattern"), 20) == StaleReason::VersionChanged);
    auto const retargeted = tabs.Capture(10, L"pattern");
    auto picked = FindSavedPatternPick(pattern, view);
    VERIFY_IS_TRUE(picked.Kind == PatternPick::EventLane);
    VERIFY_ARE_EQUAL(uint16_t{ 7 }, picked.Step);
    VERIFY_IS_TRUE(picked.StepPickedByKeys);

    song.Tracks[1].Timeline.push_back(song.Tracks[0].Timeline.back());
    song.Tracks[0].Timeline.pop_back();
    tabs.Reconcile(10, song);
    VERIFY_IS_TRUE(dialog.Check(tabs.Check(retargeted, 10, L"pattern"), 20) == StaleReason::TrackChanged);
    auto const moved = tabs.ReconciledPane(retargeted);
    VERIFY_IS_TRUE(moved.Retire && moved.Replacement.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, moved.Replacement->Context.TrackId);
    picked = FindSavedPatternPick(pattern, tabs.Find(10, L"pattern")->View);
    VERIFY_IS_TRUE(picked.Kind == PatternPick::EventLane && picked.StepPickedByKeys);

    // A closed and reopened editor must not inherit a pending dialog or its old selection.
    VERIFY_IS_TRUE(tabs.Close(10, L"pattern"));
    VERIFY_IS_TRUE(tabs.Open(song, moved.Replacement->Context) == StaleReason::None);
    VERIFY_IS_TRUE(dialog.Check(tabs.Check(*moved.Replacement, 10, L"pattern"), 20) == StaleReason::ObjectGone);
    picked = FindSavedPatternPick(pattern, tabs.Find(10, L"pattern")->View);
    VERIFY_IS_TRUE(picked.Kind == PatternPick::None);
    VERIFY_IS_FALSE(picked.StepPickedByKeys);
}

void ClipEditorTabsTests::PendingEditsCannotFollowFocusOrAReopenedTab()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    auto const target = tabs.Capture(10, L"notes");
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"notes") == StaleReason::None);
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"pattern") == StaleReason::ObjectGone);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"notes") == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"notes") == StaleReason::ObjectGone);
    tabs.Reset(11);
    VERIFY_IS_TRUE(tabs.Check(target, 11, L"notes") == StaleReason::DocumentChanged);
}

void ClipEditorTabsTests::QueuedControlEditsCanFollowEachOtherButNotAnOutsideEdit()
{
    ClipEditorEditBatch batch{};
    VERIFY_IS_TRUE(batch.CanApply(10, 10));
    batch = { 10, 11 };
    VERIFY_IS_TRUE(batch.CanApply(10, 11));
    VERIFY_IS_FALSE(batch.CanApply(10, 12));
    VERIFY_IS_TRUE(batch.CanApply(12, 12));
}

void ClipEditorTabsTests::PhysicalTargetsStayIndependentUntilTheirOwnOccurrenceChanges()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    auto const first = tabs.Capture(10, L"notes");
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"b" }) == StaleReason::None);
    auto const other = tabs.Capture(10, L"pattern");
    VERIFY_IS_NOT_NULL(tabs.FindTarget(first));
    VERIFY_IS_NOT_NULL(tabs.FindTarget(other));

    tabs.Find(10, L"notes")->View.NotesTool = RollTool::Strum;
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    auto const retargeted = tabs.ReconciledPane(first);
    VERIFY_IS_TRUE(retargeted.Retire && retargeted.Replacement.has_value());
    VERIFY_ARE_EQUAL(first.Instance, retargeted.Replacement->Instance);
    VERIFY_ARE_EQUAL(PlacementId{ 2 }, retargeted.Replacement->Context.Placement);
    auto const replacementTab = tabs.FindTarget(*retargeted.Replacement);
    VERIFY_IS_NOT_NULL(replacementTab);
    VERIFY_IS_TRUE(replacementTab->View.NotesTool == RollTool::Strum);
    VERIFY_IS_FALSE(tabs.ReconciledPane(other).Retire);
    VERIFY_IS_NOT_NULL(tabs.FindInstance(first));
    VERIFY_IS_NULL(tabs.FindTarget(first));
    VERIFY_IS_NOT_NULL(tabs.FindTarget(other));

    auto const second = tabs.Capture(10, L"notes");
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    auto const closed = tabs.ReconciledPane(second);
    VERIFY_IS_TRUE(closed.Retire && !closed.Replacement);
    VERIFY_IS_TRUE(tabs.Open(song, second.Context) == StaleReason::None);
    auto const reopened = tabs.Capture(10, L"notes");
    VERIFY_IS_TRUE(reopened.Instance != second.Instance);
    auto const oldAfterReopen = tabs.ReconciledPane(second);
    VERIFY_IS_TRUE(oldAfterReopen.Retire && !oldAfterReopen.Replacement);
    VERIFY_IS_FALSE(tabs.ReconciledPane(reopened).Retire);
    VERIFY_IS_NULL(tabs.FindTarget(second));
    VERIFY_IS_NOT_NULL(tabs.FindTarget(other));
    tabs.Reset(11);
    VERIFY_IS_NULL(tabs.FindTarget(other));
}

void ClipEditorTabsTests::ClipWideKeyUsesItsEarliestPlacementEvenAfterTheEditorLosesItsOwn()
{
    auto song = Song();
    int64_t const bar = TicksPerQuarterNote * 4;
    song.Harmony.emplace();
    song.Harmony->Keys = { { 0, 0, ScaleKind::Major }, { 16 * bar, 2, ScaleKind::Major } };
    song.Tracks[0].Timeline = { { L"notes", 16 * bar, 0, 1 }, { L"notes", 20 * bar, 0, 2 } };
    song.Tracks[1].Timeline = { { L"notes", 0, 0, 3 } };
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    auto const first = [&] { return FirstClipPlacementTick(song, L"notes"); };
    VERIFY_ARE_EQUAL(int64_t{ 0 }, first());
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, SongKeyAt(song, first())->Root);

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin());
    song.Tracks[1].Timeline[0].Tick = 17 * bar;
    tabs.Reconcile(10, song);
    VERIFY_IS_TRUE(tabs.Find(10, L"notes")->PlaybackContextLost);
    VERIFY_ARE_EQUAL(17 * bar, first());
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, SongKeyAt(song, first())->Root);
    song.Tracks[0].Timeline.clear();
    song.Tracks[1].Timeline.clear();
    VERIFY_ARE_EQUAL(int64_t{ 0 }, first());
}

void ClipEditorTabsTests::FinishingOnePaneDrainsOnlyItsEditsAndRetirementDropsLateWork()
{
    ClipEditorPendingEdits first, other;
    std::wstring seen;
    VERIFY_IS_TRUE(other.Add([&] { seen += L"x"; }));
    VERIFY_IS_TRUE(first.Add([&]
    {
        seen += L"a";
        first.Add([&] { seen += L"b"; });
    }));
    first.Finish();
    VERIFY_IS_TRUE(seen == L"ab");
    other.Retire();
    other.Retire();
    VERIFY_IS_FALSE(other.Add([&] { seen += L"y"; }));
    other.Finish();
    first.Finish();
    VERIFY_IS_TRUE(seen == L"ab");
}

void ClipEditorTabsTests::ReconciliationReplacesMovedPanesAndRetiresDeletedOnes()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    auto const first = tabs.Capture(10, L"notes");
    VERIFY_IS_FALSE(tabs.ReconciledPane(first).Retire);
    song.Tracks[1].Timeline.push_back(song.Tracks[0].Timeline.back());
    song.Tracks[0].Timeline.pop_back();
    tabs.Reconcile(10, song);
    auto const moved = tabs.ReconciledPane(first);
    VERIFY_IS_TRUE(moved.Retire && moved.Replacement.has_value());
    VERIFY_IS_TRUE(moved.Replacement->Context.TrackId == L"b" && moved.Replacement->Context.Placement == 2);
    VERIFY_ARE_EQUAL(first.Instance, moved.Replacement->Instance);
    VERIFY_IS_NULL(tabs.FindTarget(first));
    VERIFY_IS_NOT_NULL(tabs.FindTarget(*moved.Replacement));

    song.Tracks.pop_back();
    tabs.Reconcile(10, song);
    auto const unplaced = tabs.ReconciledPane(*moved.Replacement);
    VERIFY_IS_TRUE(unplaced.Retire && unplaced.Replacement.has_value());
    VERIFY_IS_TRUE(unplaced.Replacement->Context.TrackId.empty() && unplaced.Replacement->Context.Placement == NoPlacementId);
    VERIFY_IS_NULL(tabs.FindTarget(*moved.Replacement));
    VERIFY_IS_FALSE(tabs.ReconciledPane(*unplaced.Replacement).Retire);

    song.Clips.erase(song.Clips.begin());
    tabs.Reconcile(10, song);
    auto const deleted = tabs.ReconciledPane(*unplaced.Replacement);
    VERIFY_IS_TRUE(deleted.Retire && !deleted.Replacement);
    song = Song();
    VERIFY_IS_TRUE(tabs.Open(song, first.Context) == StaleReason::None);
    auto const reopened = tabs.ReconciledPane(first);
    VERIFY_IS_TRUE(reopened.Retire && !reopened.Replacement);
}

void ClipEditorTabsTests::ClipboardWorkCannotResumeOnAReplacementRootForTheSameTab()
{
    auto song = Song();
    auto root = std::make_shared<int>(0);
    auto edit = std::make_shared<EditCommandContext>();
    edit->EditorTargetIsCurrent = [weak = std::weak_ptr{ root }] { return !weak.expired(); };
    CommandContext command{ .Document = 10, .DocumentVersion = 2,
        .Editor = EditorContext{ 10, L"notes", L"a", 1 }, .Editing = edit };
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 2, command, true) == StaleReason::None);
    root = std::make_shared<int>(0);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 2, command, true) == StaleReason::ObjectGone);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 3, command, true) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 2, command, false) == StaleReason::None);
}

void ClipEditorTabsTests::NotePickerFollowsOnlyItsOwnEditsToTheOriginalTab()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    auto const target = tabs.Capture(10, L"notes");
    ClipEditorInteraction picker{ 20 };
    auto const check = [&](uint64_t version) { return picker.Check(tabs.Check(target, 10, L"notes"), version); };

    VERIFY_IS_TRUE(check(20) == StaleReason::None);
    picker.AfterEdit(true, 21);
    VERIFY_IS_TRUE(check(21) == StaleReason::None);
    picker.AfterEdit(true, 22);
    VERIFY_IS_TRUE(check(22) == StaleReason::None);
    picker.AfterEdit(false, 23);
    VERIFY_IS_TRUE(check(23) == StaleReason::VersionChanged);
    picker.AfterEdit(true, 24);
    VERIFY_IS_TRUE(check(24) == StaleReason::VersionChanged);

    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    VERIFY_IS_TRUE(check(22) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    VERIFY_IS_TRUE(check(22) == StaleReason::ObjectGone);
}
